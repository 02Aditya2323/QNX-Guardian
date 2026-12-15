/* gplant — kinematic plant + scripted actors + ground truth on /gdn_plant.
 *
 * Responsibilities (CLAUDE.md §4, §6, §7, §8.2 DR1):
 *   - 200 Hz physics loop (PLANT_HZ) advancing the ego via libgdn_dyn.
 *   - Owns /gdn_plant (seqlock, mode 0640 group 750). No AI gid can open it.
 *   - name_attach("guardian/plant"), accepts SETPOINT from gctl only.
 *   - Sender-pid check at app level (compiled out for GD-k via
 * -DGDN_NO_APP_SENDER_CHECK).
 *   - DR1 hold-last-setpoint while gctl is silent-but-alive.
 *   - DR1 actuator fallback: on _PULSE_CODE_DISCONNECT from gctl, brake at 6
 * m/s².
 *   - Scripted sweeper + oncoming car + pedestrian (CLAUDE.md §4.3).
 *   - Appends to the plant ring (consumer: gobs).
 *
 * Priority 200. 2 threads: the 200 Hz plant thread (base 200) and a message
 * thread (base 200) that receives setpoints + pulses. We don't give the plant
 * thread the message channel because the handler would re-prioritise under PI
 * and we want plant stepping at 200 regardless of sender priority.
 */
#define _QNX_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/iomsg.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "gdn_evidence.h"
#include "gdn_road.h"
static gdn_road_t road;
#include "gdn_msg.h"
#include "gdn_state.h"
#include "libgdn_dyn.h"
#include "libgdn_geom.h"

#ifndef PLANT_HZ
#define PLANT_HZ GDN_PLANT_HZ
#endif
#define PLANT_DT_NS (1000000000ull / PLANT_HZ)
#define PLANT_DT (1.0f / (float)PLANT_HZ)

#define HOLD_LAST_MAX_TICKS                                                                        \
    40u                          /* 200 ms of silence => still hold last, DR1                      \
                                  */
#define DISCONNECT_BRAKE_A -6.0f /* DR1 actuator fallback */

#ifndef GDN_NO_APP_SENDER_CHECK
#define APP_SENDER_CHECK 1
#else
#define APP_SENDER_CHECK 0
#endif

#ifndef GDN_IGNORE_DISCONNECT
#define HANDLE_DISCONNECT 1
#else
#define HANDLE_DISCONNECT 0
#endif

static gdn_plant_shm_t *g_shm = NULL;
static volatile int g_run = 1;

/* Atomic pair: no partially updated steering/acceleration setpoint. */
static uint64_t g_command;
static uint64_t g_receives;
static int g_ctl_dead, g_ctl_pid, g_ctl_scoid = -1;
static gdn_log_t *g_plant_log, *g_rx_log;
static uint64_t g_rx_seq;
/* Signal handling */
static void on_sig(int s) {
    (void)s;
    g_run = 0;
}

/* ---------- actor scripting ---------- */

typedef struct {
    uint32_t id;
    uint32_t type;
    float x, y, psi, v;
    float L, W;
    /* script-specific fields */
    float scripted_v; /* initial speed */
    float psi_rate;   /* for pedestrians crossing */
    uint64_t t_start_ns;
    int kind;            /* 0 nothing, 1 sweeper, 2 oncoming, 3 pedestrian, 4 side impact, 5 walker */
    uint64_t trigger_ns; /* when it starts (pedestrian) */
} actor_sim_t;

#define MAX_SIM_ACTORS 4
static actor_sim_t g_actors[MAX_SIM_ACTORS];
static uint32_t g_n_actors = 0;

/* Sweeper: enters loading bay per CLAUDE.md §4.3 equations, exact.
 *  v = 2.5 until x_c = 64.0; then constant decel to v = 0 at x_c = 78.5
 *  lateral: s = clamp((x_c - 64)/14, 0, 1); y_c = 1.75 - 3.05·(1 - cos πs)/2
 *  psi = -atan(3.05·π/(2·14)·sin πs)
 */
static void step_sweeper(actor_sim_t *a, float dt) {
    const float v0 = 2.5f;
    const float x_pre = 64.0f, x_stop = 78.5f, dx = x_stop - x_pre;
    const float dec = (v0 * v0) / (2.0f * dx); /* ≈ 0.215 */
    if (a->x < x_pre) {
        a->v = v0;
        a->x += a->v * dt;
        a->y = 1.75f;
        a->psi = 0.0f;
    } else if (a->x < x_stop) {
        a->v = sqrtf(fmaxf(0, v0 * v0 - 2.0f * dec * (a->x - x_pre)));
        if (a->v < 0.0f)
            a->v = 0.0f;
        a->x += a->v * dt;
        float sfrac = (a->x - x_pre) / 14.0f;
        if (sfrac < 0)
            sfrac = 0;
        else if (sfrac > 1)
            sfrac = 1;
        float cos_term = cosf(3.14159265f * sfrac);
        a->y = 1.75f - 3.05f * (1.0f - cos_term) * 0.5f;
        /* heading */
        float sin_term = sinf(3.14159265f * sfrac);
        a->psi = -atan2f(3.05f * 3.14159265f / (2.0f * 14.0f) * sin_term, 1.0f);
    } else {
        a->x = 78.5f;
        a->y = -1.30f;
        a->psi = 0;
        a->v = 0.0f;
        /* y stays at final value, psi relaxes to 0 for a parked sweeper */
    }
}

/* Oncoming car: constant speed in -x direction. */
static void step_oncoming(actor_sim_t *a, float dt) {
    a->psi = 3.14159265f;
    a->v = 8.0f;
    a->x -= a->v * dt;
}

/* Pedestrian: waits on south sidewalk, then crosses north at 1.4 m/s when t >
 * trigger. */
static void step_pedestrian(actor_sim_t *a, float dt, uint64_t t_ns) {
    if (t_ns < a->trigger_ns) {
        a->v = 0.0f;
        return;
    }
    a->psi = 1.57079632f; /* +y */
    a->v = 1.4f;
    a->y += a->v * dt;
}

static void step_actors(uint64_t t_ns, float dt) {
    for (uint32_t i = 0; i < g_n_actors; ++i) {
        actor_sim_t *a = &g_actors[i];
        switch (a->kind) {
        case 1:
            step_sweeper(a, dt);
            break;
        case 2:
            step_oncoming(a, dt);
            break;
        case 4:
            /* Scripted lateral impact fixture. Release the actor just ahead
             * of the moving bumper, independent of host scheduling jitter. */
            if (!a->t_start_ns && t_ns >= a->trigger_ns && g_shm->ego.v > 2) {
                a->t_start_ns = t_ns;
                a->x = g_shm->ego.x + GDN_VEH_FRONT_OH + .6f;
                a->y = g_shm->ego.y;
            }
            if (a->t_start_ns)
                step_pedestrian(a, dt, t_ns);
            break;
        case 3:
            step_pedestrian(a, dt, t_ns);
            break;
        case 5:
            /* Walker: steps off the kerb when the shuttle's front is within
             * trigger metres, so the crossing meets a car driven at any pace. */
            if (!a->t_start_ns && g_shm->ego.v > 1 &&
                a->x - (g_shm->ego.x + GDN_VEH_FRONT_OH) <= (float)(a->trigger_ns / 1e9))
                a->t_start_ns = t_ns;
            if (a->t_start_ns)
                step_pedestrian(a, dt, UINT64_MAX);
            break;
        default:
            break;
        }
    }
}

/* ---------- shm init ---------- */

static int init_shm(void) {
    int fd = shm_open(GDN_SHM_PLANT, O_RDWR | O_CREAT | O_TRUNC, 0640);
    if (fd < 0) {
        perror("shm_open");
        return -1;
    }
    if (ftruncate(fd, sizeof(gdn_plant_shm_t)) < 0) {
        perror("ftruncate");
        return -1;
    }
    /* Group 750 must own the segment so gctl/gsup/gobs (group 750) can read it,
     * while the AI (gid 760) cannot. We set the group via fchown; the mode is
     * already 0640. Launcher runs gplant as uid 701 gid 750. */
    (void)fchown(fd, -1, 750);
    void *p = mmap(NULL, sizeof(gdn_plant_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        perror("mmap");
        close(fd);
        return -1;
    }
    close(fd);
    g_shm = (gdn_plant_shm_t *)p;
    memset(g_shm, 0, sizeof(*g_shm));
    g_shm->magic = GDN_STATE_MAGIC;
    g_shm->version = GDN_STATE_VERSION;
    return 0;
}

/* Scenario files are generated from frozen YAML by host/scenario.py. */
static int load_scenario(const char *name) {
    char path[256];
    if (!name || !*name)
        name = "act1_overtake";
    if (strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
        strlen(name))
        return -1;
    snprintf(path, sizeof path, "/data/guardian/scenarios/%s.cfg", name);
    if (gdn_load_road(&road, name))
        return -1;
    FILE *f = fopen(path, "r");
    if (!f) {
        perror(path);
        return -1;
    }
    char line[512];
    g_n_actors = 0;
    while (fgets(line, sizeof line, f)) {
        float x, y, psi, v;
        unsigned id, type, kind;
        float L, W, trigger;
        if (sscanf(line, "ego %f %f %f %f", &x, &y, &psi, &v) == 4) {
            g_shm->ego = (gdn_ego_t){x, y, psi, v, 0, 0};
        } else if (sscanf(line, "actor %u %u %u %f %f %f %f %f %f %f", &id, &type, &kind, &x, &y,
                          &psi, &v, &L, &W, &trigger) == 10) {
            if (g_n_actors >= MAX_SIM_ACTORS) {
                fclose(f);
                return -1;
            }
            g_actors[g_n_actors++] = (actor_sim_t){.id = id,
                                                   .type = type,
                                                   .kind = kind,
                                                   .x = x,
                                                   .y = y,
                                                   .psi = psi,
                                                   .v = v,
                                                   .L = L,
                                                   .W = W,
                                                   .trigger_ns = (uint64_t)(trigger * 1e9)};
        }
    }
    fclose(f);
    return 0;
}

typedef union {
    gdn_setpoint_t sp;
    struct _pulse pulse;
    char pad[256];
} msg_buf_t;
static void *msg_thread(void *unused) {
    (void)unused;
    name_attach_t *a = name_attach(NULL, GDN_NAME_PLANT, 0);
    if (!a) {
        perror("plant name_attach");
        exit(1);
    }
    fprintf(stderr, "[gplant] ready pid=%d chid=%d\n", getpid(), a->chid);
    while (g_run) {
        msg_buf_t m = {0};
        struct _msg_info info;
        int r = MsgReceive(a->chid, &m, sizeof m, &info);
        if (r < 0)
            continue;
        if (r == 0) {
            if (m.pulse.code == _PULSE_CODE_DISCONNECT) {
                if (HANDLE_DISCONNECT && m.pulse.scoid == g_ctl_scoid)
                    __atomic_store_n(&g_ctl_dead, 1, __ATOMIC_RELEASE);
                ConnectDetach(m.pulse.scoid);
            }
            continue;
        }
        if (m.sp.hdr.type == _IO_CONNECT) {
            MsgReply(r, EOK, NULL, 0);
            continue;
        }
        if (m.sp.hdr.type <= _IO_MAX) {
            MsgError(r, ENOSYS);
            continue;
        }
        if (m.sp.hdr.type == GDN_MSG_PROBE) {
            uint64_t n = __atomic_load_n(&g_receives, __ATOMIC_ACQUIRE);
            MsgReply(r, EOK, &n, sizeof n);
            continue;
        }
        int e = 0;
        if (m.sp.hdr.type != GDN_MSG_SETPOINT || m.sp.hdr.version != GDN_PROTO_VERSION ||
            m.sp.hdr.size != sizeof m.sp || info.srcmsglen != sizeof m.sp)
            e = EBADMSG;
        else if (APP_SENDER_CHECK && g_ctl_pid && info.pid != g_ctl_pid)
            e = EACCES;
        else if (!isfinite(m.sp.steer_rad) || !isfinite(m.sp.accel_mps2))
            e = EINVAL;
        if (!e) {
            if (!g_ctl_pid) {
                g_ctl_pid = info.pid;
                g_ctl_scoid = info.scoid;
            }
            gdn_setpt_t pair = {m.sp.steer_rad, m.sp.accel_mps2};
            uint64_t bits;
            memcpy(&bits, &pair, sizeof bits);
            __atomic_store_n(&g_command, bits, __ATOMIC_RELEASE);
            __atomic_fetch_add(&g_receives, 1, __ATOMIC_RELEASE);
        }
        gdn_event_t ev = {.seq = ++g_rx_seq,
                          .t_ns = gdn_now(),
                          .kind = e ? 5 : 4,
                          .code = e,
                          .pid = getpid(),
                          .peer = info.pid,
                          .cmd_id = m.sp.tick,
                          .data = {m.sp.steer_rad, m.sp.accel_mps2}};
        gdn_log_push(g_rx_log, &ev, sizeof ev);
        if (e)
            MsgError(r, e);
        else
            MsgReply(r, EOK, NULL, 0);
    }
    return NULL;
}
static int plant_loop(void) {
    gdn_dyn_state_t state = gdn_ego(g_shm);
    int ch = gdn_timer(PLANT_HZ, 200);
    if (ch < 0) {
        perror("plant timer");
        return 1;
    }
    uint64_t expected = gdn_now() + PLANT_DT_NS, overruns = 0;
    while (g_run) {
        struct _pulse p;
        if (MsgReceivePulse(ch, &p, sizeof p, NULL) < 0)
            continue;
        uint64_t t = gdn_now(), late = t > expected ? t - expected : 0;
        expected += PLANT_DT_NS;
        if (late >= PLANT_DT_NS) {
            uint64_t missed = late / PLANT_DT_NS;
            overruns += missed;
            expected += missed * PLANT_DT_NS;
        }
        uint64_t bits = __atomic_load_n(&g_command, __ATOMIC_ACQUIRE);
        gdn_setpt_t pair;
        memcpy(&pair, &bits, sizeof pair);
        int fallback = __atomic_load_n(&g_ctl_dead, __ATOMIC_ACQUIRE);
        if (fallback) {
            pair.steer_rad = state.delta;
            pair.accel_mps2 = -6;
        }
        gdn_dyn_step(&state, pair.steer_rad, pair.accel_mps2, PLANT_DT);
        step_actors((g_shm->tick + 1) * PLANT_DT_NS, PLANT_DT);
        gdn_seq_write_begin(&g_shm->state_seq);
        g_shm->tick++;
        g_shm->t_truth_ns = t;
        g_shm->ego = (gdn_ego_t){state.x, state.y, state.psi, state.v, state.delta, state.a};
        g_shm->last_setpoint = pair;
        g_shm->n_actors = g_n_actors;
        double seconds = (double)g_shm->tick / PLANT_HZ;
        g_shm->signal_state = gdn_signal_at(&road, seconds);
        g_shm->signal_stop_x = road.line;
        unsigned previous_contact = g_shm->active_contact;
        g_shm->active_contact = 0;
        gdn_obb_t ego;
        gdn_ego_obb(state.x, state.y, state.psi, &ego);
        for (unsigned i = 0; i < g_n_actors; i++) {
            actor_sim_t *a = &g_actors[i];
            g_shm->actors[i] =
                (gdn_actor_t){a->id, a->type, a->x, a->y, a->psi, a->v, a->L, a->W, t, 0};
            for (unsigned j = 0; j < road.nb; j++)
                if (road.arms[j].id == a->id && seconds >= road.arms[j].on &&
                    seconds < road.arms[j].off)
                    g_shm->actors[i].flags = 1;
            {
                gdn_obb_t body;
                gdn_actor_obb(a->x, a->y, a->psi, a->L, a->W, &body);
                int hit = a->type == GDN_ACTOR_PEDESTRIAN
                              ? gdn_obb_disk_overlap(&ego, (gdn_vec2_t){a->x, a->y}, a->L)
                              : gdn_obb_overlap(&ego, &body);
                if (hit) {
                    g_shm->active_contact = a->id;
                    if (!previous_contact) {
                        if (!g_shm->contact)
                            g_shm->contact = a->id;
                        g_shm->contact_tick = g_shm->tick;
                    }
                }
            }
        }
        gdn_seq_write_end(&g_shm->state_seq);
        gdn_wire_t w;
        gdn_wire(g_shm, &w);
        w.overruns = overruns;
        w.release_late_ns = late;
        w.flags = fallback | (PLANT_HZ << 16);
        w.recv_count = __atomic_load_n(&g_receives, __ATOMIC_ACQUIRE);
        w.sender_pid = g_ctl_pid;
        gdn_log_push(g_plant_log, &w, sizeof w);
    }
    return 0;
}
int main(void) {
    signal(SIGTERM, on_sig);
    signal(SIGINT, on_sig);
    if (init_shm() < 0 || load_scenario(getenv("GDN_PLANT_SCENARIO")) < 0)
        return 1;
    g_plant_log = gdn_log_open("/gdn_log_plant", 32768, sizeof(gdn_wire_t), 1);
    g_rx_log = gdn_log_open("/gdn_log_plant_rx", 8192, sizeof(gdn_event_t), 1);
    if (!g_plant_log || !g_rx_log)
        return 1;
    if (gdn_priority(200))
        return 1;
    pthread_t th;
    int e = gdn_thread(&th, msg_thread, NULL, 200);
    if (e) {
        errno = e;
        perror("plant thread");
        return 1;
    }
    return plant_loop();
}
