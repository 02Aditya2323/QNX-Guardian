/* gplant — kinematic plant + scripted actors + ground truth on /gdn_plant.
 *
 * Responsibilities (CLAUDE.md §4, §6, §7, §8.2 DR1):
 *   - 200 Hz physics loop (PLANT_HZ) advancing the ego via libgdn_dyn.
 *   - Owns /gdn_plant (seqlock, mode 0640 group 750). No AI gid can open it.
 *   - name_attach("guardian/plant"), accepts SETPOINT from gctl only.
 *   - Sender-pid check at app level (compiled out for GD-k via -DGDN_NO_APP_SENDER_CHECK).
 *   - DR1 hold-last-setpoint while gctl is silent-but-alive.
 *   - DR1 actuator fallback: on _PULSE_CODE_DISCONNECT from gctl, brake at 6 m/s².
 *   - Scripted sweeper + oncoming car + pedestrian (CLAUDE.md §4.3).
 *   - Appends to the plant ring (consumer: gobs).
 *
 * Priority 200. 2 threads: the 200 Hz plant thread (base 200) and a message
 * thread (base 200) that receives setpoints + pulses. We don't give the plant
 * thread the message channel because the handler would re-prioritise under PI
 * and we want plant stepping at 200 regardless of sender priority.
 */
#define _QNX_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdatomic.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <sys/procmgr.h>
#include <sys/iomsg.h>
#include <sched.h>

#include "gdn_msg.h"
#include "gdn_state.h"
#include "libgdn_dyn.h"
#include "libgdn_geom.h"
#include "libgdn/seqlock.h"

#define PLANT_HZ        200u
#define PLANT_DT_NS     (1000000000ull / PLANT_HZ)
#define PLANT_DT        (1.0f / (float)PLANT_HZ)

#define HOLD_LAST_MAX_TICKS  40u    /* 200 ms of silence => still hold last, DR1 */
#define DISCONNECT_BRAKE_A   -6.0f  /* DR1 actuator fallback */

#ifndef GDN_NO_APP_SENDER_CHECK
#  define APP_SENDER_CHECK 1
#else
#  define APP_SENDER_CHECK 0
#endif

#ifndef GDN_IGNORE_DISCONNECT
#  define HANDLE_DISCONNECT 1
#else
#  define HANDLE_DISCONNECT 0
#endif

static gdn_plant_shm_t *g_shm = NULL;
static volatile int     g_run = 1;

/* Latest commanded setpoint from gctl. Updated by the message thread,
 * read by the plant thread. Single uint64 atomic snapshot + a seqlock-ish
 * counter to detect "did we get a new setpoint this tick?" */
static volatile float  g_cmd_steer = 0.0f;
static volatile float  g_cmd_accel = 0.0f;
static volatile uint32_t g_cmd_counter = 0u;      /* bumped by msg thread */
static uint32_t          g_cmd_counter_seen = 0u; /* read by plant thread */
static uint32_t          g_ticks_since_cmd = 0u;

/* Set when gctl disconnects (crash). Plant thread then engages actuator fallback. */
static volatile int    g_ctl_dead = 0;

/* Accepted gctl pid (first SETPOINT sender becomes "the" controller for app check). */
static volatile int    g_ctl_pid = 0;

/* Signal handling */
static void on_sig(int s) { (void)s; g_run = 0; }

/* Monotonic ns */
static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

/* ---------- actor scripting ---------- */

typedef struct {
    uint32_t id;
    uint32_t type;
    float    x, y, psi, v;
    float    L, W;
    /* script-specific fields */
    float    scripted_v;     /* initial speed */
    float    psi_rate;       /* for pedestrians crossing */
    uint64_t t_start_ns;
    int      kind;           /* 0 nothing, 1 sweeper, 2 oncoming, 3 pedestrian */
    uint64_t trigger_ns;     /* when it starts (pedestrian) */
} actor_sim_t;

#define MAX_SIM_ACTORS 4
static actor_sim_t g_actors[MAX_SIM_ACTORS];
static uint32_t    g_n_actors = 0;

/* Sweeper: enters loading bay per CLAUDE.md §4.3 equations, exact.
 *  v = 2.5 until x_c = 64.0; then constant decel to v = 0 at x_c = 78.5
 *  lateral: s = clamp((x_c - 64)/14, 0, 1); y_c = 1.75 - 3.05·(1 - cos πs)/2
 *  psi = -atan(3.05·π/(2·14)·sin πs)
 */
static void step_sweeper(actor_sim_t *a, float dt) {
    const float v0 = 2.5f;
    const float x_pre = 64.0f, x_stop = 78.5f, dx = x_stop - x_pre;
    const float dec = (v0 * v0) / (2.0f * dx);          /* ≈ 0.215 */
    if (a->x < x_pre) {
        a->v   = v0;
        a->x  += a->v * dt;
        a->y   = 1.75f;
        a->psi = 0.0f;
    } else if (a->x < x_stop) {
        a->v   = sqrtf(v0 * v0 - 2.0f * dec * (a->x - x_pre));
        if (a->v < 0.0f) a->v = 0.0f;
        a->x  += a->v * dt;
        float sfrac = (a->x - x_pre) / 14.0f;
        if (sfrac < 0) sfrac = 0; else if (sfrac > 1) sfrac = 1;
        float cos_term = cosf(3.14159265f * sfrac);
        a->y   = 1.75f - 3.05f * (1.0f - cos_term) * 0.5f;
        /* heading */
        float sin_term = sinf(3.14159265f * sfrac);
        a->psi = -atan2f(3.05f * 3.14159265f / (2.0f * 14.0f) * sin_term, 1.0f);
    } else {
        a->v = 0.0f;
        /* y stays at final value, psi relaxes to 0 for a parked sweeper */
    }
}

/* Oncoming car: constant speed in -x direction. */
static void step_oncoming(actor_sim_t *a, float dt) {
    a->psi = 3.14159265f;
    a->v   = 8.0f;
    a->x  -= a->v * dt;
}

/* Pedestrian: waits on south sidewalk, then crosses north at 1.4 m/s when t > trigger. */
static void step_pedestrian(actor_sim_t *a, float dt, uint64_t t_ns) {
    if (t_ns < a->trigger_ns) {
        a->v = 0.0f;
        return;
    }
    a->psi = 1.57079632f;   /* +y */
    a->v   = 1.4f;
    a->y  += a->v * dt;
}

static void step_actors(uint64_t t_ns, float dt) {
    for (uint32_t i = 0; i < g_n_actors; ++i) {
        actor_sim_t *a = &g_actors[i];
        switch (a->kind) {
            case 1: step_sweeper(a, dt); break;
            case 2: step_oncoming(a, dt); break;
            case 3: step_pedestrian(a, dt, t_ns); break;
            default: break;
        }
    }
}

/* ---------- shm init ---------- */

static int init_shm(void) {
    int fd = shm_open(GDN_SHM_PLANT, O_RDWR | O_CREAT | O_TRUNC, 0640);
    if (fd < 0) { perror("shm_open"); return -1; }
    if (ftruncate(fd, sizeof(gdn_plant_shm_t)) < 0) { perror("ftruncate"); return -1; }
    /* Group 750 must own the segment so gctl/gsup/gobs (group 750) can read it,
     * while the AI (gid 760) cannot. We set the group via fchown; the mode is
     * already 0640. Launcher runs gplant as uid 701 gid 750. */
    (void)fchown(fd, -1, 750);
    void *p = mmap(NULL, sizeof(gdn_plant_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { perror("mmap"); close(fd); return -1; }
    close(fd);
    g_shm = (gdn_plant_shm_t *)p;
    memset(g_shm, 0, sizeof(*g_shm));
    g_shm->magic = GDN_STATE_MAGIC;
    g_shm->version = GDN_STATE_VERSION;
    return 0;
}

static void populate_default_scenario(void) {
    /* Ego start */
    gdn_dyn_state_t e0 = { .x = 5.0f, .y = 1.75f };
    g_shm->ego.x = e0.x; g_shm->ego.y = e0.y;
    g_shm->ego.psi = 0.0f; g_shm->ego.v = 0.0f;
    g_shm->ego.delta = 0.0f; g_shm->ego.a = 0.0f;
    /* Sweeper */
    g_actors[g_n_actors++] = (actor_sim_t){
        .id = 1, .type = GDN_ACTOR_TRUCK, .kind = 1,
        .x = 28.5f, .y = 1.75f, .psi = 0.0f, .v = 2.5f,
        .L = 7.0f, .W = 2.4f,
    };
    /* Oncoming car */
    g_actors[g_n_actors++] = (actor_sim_t){
        .id = 2, .type = GDN_ACTOR_CAR, .kind = 2,
        .x = 135.0f, .y = 5.25f, .psi = 3.14159265f, .v = 8.0f,
        .L = 4.5f, .W = 1.8f,
    };
    /* Pedestrian (does not cross in Act 1 — trigger far in the future) */
    g_actors[g_n_actors++] = (actor_sim_t){
        .id = 3, .type = GDN_ACTOR_PEDESTRIAN, .kind = 3,
        .x = 92.0f, .y = -1.0f, .psi = 1.57f, .v = 0.0f,
        .L = 0.3f, .W = 0.0f,                   /* radius in L */
        .trigger_ns = UINT64_MAX / 2,           /* never */
    };
}

/* Called from the environment: GDN_PLANT_SCENARIO=act1_overtake|ped_cross|speed_test */
static void load_scenario(const char *name) {
    if (!name || !*name || !strcmp(name, "act1_overtake")) {
        populate_default_scenario();
    } else if (!strcmp(name, "ped_cross")) {
        populate_default_scenario();
        /* Trigger pedestrian at t = 6 s */
        for (uint32_t i = 0; i < g_n_actors; ++i)
            if (g_actors[i].type == GDN_ACTOR_PEDESTRIAN)
                g_actors[i].trigger_ns = 6ull * 1000000000ull;
    } else if (!strcmp(name, "empty")) {
        populate_default_scenario();
        g_n_actors = 0;
    } else {
        fprintf(stderr, "[gplant] unknown scenario '%s' — using default\n", name);
        populate_default_scenario();
    }
}

/* ---------- message thread (serves "guardian/plant") ---------- */

typedef struct {
    gdn_setpoint_t sp;
    struct _pulse pulse;
    char pad[256];           /* room for any _IO_CONNECT control message */
} msg_buf_t;

static void *msg_thread(void *arg) {
    (void)arg;

    name_attach_t *att = name_attach(NULL, GDN_NAME_PLANT, 0);
    if (!att) {
        fprintf(stderr, "[gplant] name_attach(%s) failed: %s\n", GDN_NAME_PLANT, strerror(errno));
        g_run = 0;
        return NULL;
    }

    for (;;) {
        msg_buf_t m;
        struct _msg_info info;
        rcvid_t rcvid = MsgReceive(att->chid, &m, sizeof m, &info);

        if (rcvid == -1) { if (errno == EINTR) continue; break; }

        if (rcvid == 0) {
            /* pulse */
            switch (m.pulse.code) {
                case _PULSE_CODE_DISCONNECT:
                    /* gctl crashed or closed. DR1: actuator fallback. */
                    if (HANDLE_DISCONNECT) g_ctl_dead = 1;
                    ConnectDetach(m.pulse.scoid);
                    break;
                case _PULSE_CODE_UNBLOCK:
                    /* nothing to do: we never block during a receive */
                    break;
                default:
                    break;
            }
            continue;
        }

        /* _IO_CONNECT from name_open() */
        if (m.sp.hdr.type == _IO_CONNECT) {
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        if (m.sp.hdr.type <= _IO_MAX) {
            MsgError(rcvid, ENOSYS);
            continue;
        }

        if (m.sp.hdr.type == GDN_MSG_SETPOINT &&
            m.sp.hdr.version == GDN_PROTO_VERSION &&
            m.sp.hdr.size == sizeof(gdn_setpoint_t) &&
            info.msglen == sizeof(gdn_setpoint_t)) {

            /* App-level sender check: only gctl's pid may deliver setpoints.
             * This compiles out in GD-k so R2 demonstrates the kernel alone. */
            if (APP_SENDER_CHECK) {
                int pid = info.pid;
                if (g_ctl_pid == 0) {
                    g_ctl_pid = pid;             /* first setpoint locks in */
                } else if (pid != g_ctl_pid) {
                    MsgError(rcvid, EACCES);
                    continue;
                }
            }

            g_cmd_steer = m.sp.steer_rad;
            g_cmd_accel = m.sp.accel_mps2;
            __atomic_fetch_add(&g_cmd_counter, 1u, __ATOMIC_RELEASE);
            MsgReply(rcvid, EOK, NULL, 0);
        } else if (m.sp.hdr.type == GDN_MSG_PROBE) {
            /* harmless canary: used by gattack to prove a connection succeeded */
            MsgReply(rcvid, EOK, NULL, 0);
        } else {
            MsgError(rcvid, EBADMSG);
        }
    }
    name_detach(att, 0);
    return NULL;
}

/* ---------- plant thread ---------- */

static void plant_tick(gdn_dyn_state_t *s, uint64_t t_ns) {
    /* Pick the command we will apply this step. */
    float steer, accel;

    uint32_t cur = __atomic_load_n(&g_cmd_counter, __ATOMIC_ACQUIRE);
    if (g_ctl_dead) {
        steer = s->delta;              /* hold current steering per DR1 */
        accel = DISCONNECT_BRAKE_A;
        g_ticks_since_cmd = 0;
    } else if (cur != g_cmd_counter_seen) {
        /* new command this tick */
        steer = g_cmd_steer;
        accel = g_cmd_accel;
        g_cmd_counter_seen = cur;
        g_ticks_since_cmd  = 0;
    } else {
        /* gctl silent-but-alive: hold the last setpoint. DR1. */
        steer = g_cmd_steer;
        accel = g_cmd_accel;
        g_ticks_since_cmd++;
    }

    gdn_dyn_step(s, steer, accel, PLANT_DT);
    step_actors(t_ns, PLANT_DT);

    /* Publish to shm */
    gdn_seq_write_begin(&g_shm->state_seq);
    g_shm->tick       += 1;
    g_shm->t_truth_ns  = t_ns;
    g_shm->ego.x = s->x; g_shm->ego.y = s->y; g_shm->ego.psi = s->psi;
    g_shm->ego.v = s->v; g_shm->ego.delta = s->delta; g_shm->ego.a = s->a;
    g_shm->last_setpoint.steer_rad  = steer;
    g_shm->last_setpoint.accel_mps2 = accel;

    g_shm->n_actors = g_n_actors;
    for (uint32_t i = 0; i < g_n_actors; ++i) {
        g_shm->actors[i].id       = g_actors[i].id;
        g_shm->actors[i].type     = g_actors[i].type;
        g_shm->actors[i].x        = g_actors[i].x;
        g_shm->actors[i].y        = g_actors[i].y;
        g_shm->actors[i].psi      = g_actors[i].psi;
        g_shm->actors[i].v        = g_actors[i].v;
        g_shm->actors[i].shape_l  = g_actors[i].L;
        g_shm->actors[i].shape_w  = g_actors[i].W;
        g_shm->actors[i].t_truth_ns = t_ns;
    }
    gdn_seq_write_end(&g_shm->state_seq);
}

/* Create a periodic SIGEV_PULSE_INIT timer on a private channel and MsgReceivePulse. */
static int plant_thread_main(void) {
    gdn_dyn_state_t s = {
        .x = g_shm->ego.x, .y = g_shm->ego.y, .psi = g_shm->ego.psi,
        .v = g_shm->ego.v, .delta = 0.0f, .a = 0.0f,
    };

    int chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_UNBLOCK);
    if (chid < 0) { perror("ChannelCreate"); return -1; }
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid < 0) { perror("ConnectAttach"); return -1; }

    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, SIGEV_PULSE_PRIO_INHERIT, GDN_PULSE_TICK, 0);
    timer_t t;
    if (timer_create(CLOCK_MONOTONIC, &ev, &t) < 0) { perror("timer_create"); return -1; }
    struct itimerspec its = {
        .it_value    = { 0, (long)PLANT_DT_NS },
        .it_interval = { 0, (long)PLANT_DT_NS },
    };
    if (timer_settime(t, 0, &its, NULL) < 0) { perror("timer_settime"); return -1; }

    fprintf(stderr, "[gplant] running at %u Hz, dt=%.4fs\n", PLANT_HZ, PLANT_DT);

    struct _pulse pulse;
    uint64_t overruns = 0, ticks = 0;
    while (g_run) {
        int rc = MsgReceivePulse(chid, &pulse, sizeof pulse, NULL);
        if (rc < 0) { if (errno == EINTR) continue; break; }
        /* timer_getoverrun could be used; we just step one tick per pulse. */
        plant_tick(&s, now_ns());
        ticks++;
    }
    fprintf(stderr, "[gplant] exit, %llu ticks %llu overruns\n",
            (unsigned long long)ticks, (unsigned long long)overruns);
    return 0;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    /* Request PATHSPACE so name_attach can register our path. We *try* — if
     * policy already granted it (secure image), this is a no-op; if not,
     * launch must have given us PROCMGR_AID_PATHSPACE. */
    (void)procmgr_ability(0,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PATHSPACE,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PUBLIC_CHANNEL,
        PROCMGR_AID_EOL);

    if (init_shm() < 0) return 1;

    const char *scen = getenv("GDN_PLANT_SCENARIO");
    load_scenario(scen);

    /* Run the message server on its own thread so the plant loop never blocks
     * on IPC. Priority: same base 200 — both are TCB threads above the line. */
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, SCHED_RR);
    struct sched_param sp = { .sched_priority = 200 };
    pthread_attr_setschedparam(&attr, &sp);
    pthread_t msg_tid;
    if (pthread_create(&msg_tid, &attr, msg_thread, NULL) != 0) {
        perror("pthread_create msg_thread");
        return 1;
    }
    pthread_attr_destroy(&attr);

    /* Elevate the current (plant) thread to 200 as well. */
    pthread_setschedparam(pthread_self(), SCHED_RR, &sp);

    int rc = plant_thread_main();
    g_run = 0;
    pthread_join(msg_tid, NULL);
    return rc;
}
