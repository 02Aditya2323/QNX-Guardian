/* gctl — actuator controller. 100 Hz loop + 2 command threads.
 *
 * CLAUDE.md §6, §8.2:
 *   - loop thread @ 90 on a private channel with a 100 Hz timer pulse.
 *   - 2 command threads @ base 90 on "guardian/ctrl" (PI lifts them to sender).
 *   - Mailbox between command threads and loop thread (single-slot, atomic).
 *   - Phantom-lead memory (1 s hold-over after a perceived lead is lost).
 *   - 200 ms heartbeat watchdog from gsup → SAFE_STOP.
 *   - On setpoint send, app-check: only gsup's pid may deliver COMMAND/MODE.
 *
 * Sends SETPOINT to gplant via a cached connection ID.
 */
#define _QNX_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdatomic.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <sys/procmgr.h>
#include <sys/iomsg.h>
#include <sched.h>
#include <fcntl.h>

#include "gdn_msg.h"
#include "gdn_state.h"
#include "libgdn_ctl.h"
#include "libgdn_dyn.h"
#include "libgdn/seqlock.h"

#define CTL_HZ        100u
#define CTL_DT_NS     (1000000000ull / CTL_HZ)
#define CTL_DT_MS     (1000u / CTL_HZ)

#ifndef GDN_NO_APP_SENDER_CHECK
#  define APP_SENDER_CHECK 1
#else
#  define APP_SENDER_CHECK 0
#endif
#ifndef GDN_NO_HB
#  define HB_CHECK 1
#else
#  define HB_CHECK 0
#endif

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

/* Shared with gplant (read-only) */
static gdn_plant_shm_t *g_shm = NULL;

/* Connection to gplant setpoint channel */
static int g_plant_coid = -1;

/* Mailboxes from command threads to loop thread */
static gdn_command_t g_cmd_buf;
static volatile uint32_t g_cmd_rev = 0;      /* bumps when command threads write */
static uint32_t          g_cmd_rev_seen = 0;

static volatile uint32_t g_mode_latest = GDN_MODE_NORMAL;

static volatile int g_sup_pid = 0;           /* lock-in the first sender */

/* Heartbeat timestamp from gsup */
static volatile uint64_t g_last_hb_ns = 0;

/* Phantom lead memory: last perceived lead position and when it was last seen */
static float    g_phantom_x = 0.0f, g_phantom_y = 0.0f;
static uint64_t g_phantom_until_ns = 0;

static int init_shm_read(void) {
    int fd = shm_open(GDN_SHM_PLANT, O_RDONLY, 0);
    if (fd < 0) { perror("shm_open ro"); return -1; }
    void *p = mmap(NULL, sizeof(gdn_plant_shm_t), PROT_READ, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { perror("mmap ro"); return -1; }
    close(fd);
    g_shm = (gdn_plant_shm_t *)p;
    return 0;
}

static int connect_plant(void) {
    int fd = name_open(GDN_NAME_PLANT, 0);
    if (fd < 0) { fprintf(stderr, "[gctl] name_open(plant): %s\n", strerror(errno)); return -1; }
    g_plant_coid = fd;
    return 0;
}

/* ---------- command-server threads ---------- */

typedef union {
    gdn_hdr_t      hdr;
    gdn_command_t  cmd;
    gdn_mode_t     mode;
    struct _pulse  pulse;
    char           pad[256];
} cbuf_t;

static int g_pub_chid = -1;

static void *cmd_thread(void *arg) {
    (void)arg;
    for (;;) {
        cbuf_t m;
        struct _msg_info info;
        rcvid_t rcvid = MsgReceive(g_pub_chid, &m, sizeof m, &info);
        if (rcvid == -1) { if (errno == EINTR) continue; break; }

        if (rcvid == 0) {
            /* pulse: mostly heartbeats + disconnects */
            switch (m.pulse.code) {
                case _PULSE_CODE_DISCONNECT:
                    ConnectDetach(m.pulse.scoid);
                    break;
                case GDN_PULSE_HB:
                    g_last_hb_ns = now_ns();
                    break;
                default: break;
            }
            continue;
        }
        if (m.hdr.type == _IO_CONNECT) { MsgReply(rcvid, EOK, NULL, 0); continue; }
        if (m.hdr.type <= _IO_MAX)     { MsgError(rcvid, ENOSYS); continue; }

        /* App sender check: only gsup may send COMMAND/MODE */
        if (APP_SENDER_CHECK) {
            int pid = info.pid;
            if (g_sup_pid == 0) g_sup_pid = pid;
            else if (pid != g_sup_pid) { MsgError(rcvid, EACCES); continue; }
        }

        if (m.hdr.type == GDN_MSG_COMMAND &&
            m.hdr.version == GDN_PROTO_VERSION &&
            m.hdr.size == sizeof(gdn_command_t) &&
            info.msglen == sizeof(gdn_command_t)) {
            /* copy into mailbox; bump rev */
            memcpy(&g_cmd_buf, &m.cmd, sizeof m.cmd);
            __atomic_fetch_add(&g_cmd_rev, 1u, __ATOMIC_RELEASE);
            MsgReply(rcvid, EOK, NULL, 0);

        } else if (m.hdr.type == GDN_MSG_MODE &&
                   m.hdr.version == GDN_PROTO_VERSION &&
                   m.hdr.size == sizeof(gdn_mode_t) &&
                   info.msglen == sizeof(gdn_mode_t)) {
            uint32_t newmode = m.mode.mode;
            if (newmode == GDN_MODE_NORMAL || newmode == GDN_MODE_REDUCED || newmode == GDN_MODE_SAFE_STOP) {
                g_mode_latest = newmode;
            }
            g_last_hb_ns = now_ns();      /* MODEs also count as liveness */
            MsgReply(rcvid, EOK, NULL, 0);

        } else if (m.hdr.type == GDN_MSG_PROBE) {
            MsgReply(rcvid, EOK, NULL, 0);

        } else {
            MsgError(rcvid, EBADMSG);
        }
    }
    return NULL;
}

/* ---------- read current perceived actors from shm (ego-coords unchanged) ---------- */

static gdn_perc_t g_perc[GDN_MAX_ACTORS];
static gdn_dyn_state_t snapshot_ego(gdn_perc_set_t *out_perc) {
    gdn_dyn_state_t e;
    uint32_t start;
    for (int tries = 0; tries < 8; ++tries) {
        start = gdn_seq_read_begin(&g_shm->state_seq);
        e.x = g_shm->ego.x; e.y = g_shm->ego.y; e.psi = g_shm->ego.psi;
        e.v = g_shm->ego.v; e.delta = g_shm->ego.delta; e.a = g_shm->ego.a;
        uint32_t n = g_shm->n_actors;
        if (n > GDN_MAX_ACTORS) n = GDN_MAX_ACTORS;
        for (uint32_t i = 0; i < n; ++i) {
            g_perc[i].type = g_shm->actors[i].type;
            g_perc[i].x    = g_shm->actors[i].x;
            g_perc[i].y    = g_shm->actors[i].y;
            g_perc[i].psi  = g_shm->actors[i].psi;
            g_perc[i].v    = g_shm->actors[i].v;
            g_perc[i].L    = g_shm->actors[i].shape_l;
            g_perc[i].W    = g_shm->actors[i].shape_w;
        }
        out_perc->actors = g_perc;
        out_perc->n = n;
        if (!gdn_seq_read_retry(&g_shm->state_seq, start)) return e;
    }
    /* give up — return whatever we have */
    return e;
}

/* ---------- loop thread ---------- */

static gdn_seg_t g_seg = { .x0=5, .y0=1.75f, .x1=120.0f, .y1=1.75f,
                            .v_max=0.0f, .stop_at_end=1 };
static uint32_t  g_cmd_id_seen = 0;

static int loop_main(void) {
    int chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_UNBLOCK);
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, SIGEV_PULSE_PRIO_INHERIT, GDN_PULSE_TICK, 0);
    timer_t t;
    timer_create(CLOCK_MONOTONIC, &ev, &t);
    struct itimerspec its = { .it_value={0,(long)CTL_DT_NS}, .it_interval={0,(long)CTL_DT_NS} };
    timer_settime(t, 0, &its, NULL);

    uint32_t tick = 0;
    fprintf(stderr, "[gctl] loop running at %u Hz\n", CTL_HZ);
    while (g_run) {
        struct _pulse p;
        if (MsgReceivePulse(chid, &p, sizeof p, NULL) < 0) {
            if (errno == EINTR) continue;
            break;
        }

        /* Update the current segment from the mailbox if a new COMMAND arrived */
        uint32_t cur = __atomic_load_n(&g_cmd_rev, __ATOMIC_ACQUIRE);
        if (cur != g_cmd_rev_seen) {
            if (g_cmd_buf.cmd_id > g_cmd_id_seen) {
                g_seg.x0 = g_cmd_buf.x0; g_seg.y0 = g_cmd_buf.y0;
                g_seg.x1 = g_cmd_buf.x1; g_seg.y1 = g_cmd_buf.y1;
                g_seg.v_max = g_cmd_buf.v_max;
                g_seg.stop_at_end = g_cmd_buf.stop_at_end;
                g_cmd_id_seen = g_cmd_buf.cmd_id;
            }
            g_cmd_rev_seen = cur;
        }

        /* Read ground truth + actors */
        gdn_perc_set_t P = { .actors = NULL, .n = 0 };
        gdn_dyn_state_t ego = snapshot_ego(&P);

        /* Phantom-lead hold-over: find current lead; if we had one last tick
         * and it is gone now, retain it as stationary for 1 s. */
        static uint32_t prev_lead_id = 0;
        uint32_t cur_lead_id = 0;
        float cur_lead_x = 0, cur_lead_y = 0;
        {
            /* find nearest actor in the following band (same geometry as gap law) */
            float dx = g_seg.x1 - g_seg.x0, dy = g_seg.y1 - g_seg.y0;
            float seglen = sqrtf(dx*dx + dy*dy);
            if (seglen > 1e-4f) {
                float ux = dx/seglen, uy = dy/seglen;
                float fx = ego.x + GDN_VEH_FRONT_OH * cosf(ego.psi);
                float fy = ego.y + GDN_VEH_FRONT_OH * sinf(ego.psi);
                float best = 1e9f;
                for (uint32_t i = 0; i < P.n; ++i) {
                    if (P.actors[i].type == 0) continue;
                    float rx = P.actors[i].x - fx, ry = P.actors[i].y - fy;
                    float along =  rx*ux + ry*uy;
                    float across= -rx*uy + ry*ux;
                    float halfL = (P.actors[i].L > 0 ? P.actors[i].L*0.5f : P.actors[i].L);
                    if (along < 0 || along > 60) continue;
                    if (fabsf(across) > 1.2f + halfL) continue;
                    if (along < best) {
                        best = along;
                        cur_lead_id = i + 1;        /* 1-based; 0 == none */
                        cur_lead_x  = P.actors[i].x;
                        cur_lead_y  = P.actors[i].y;
                    }
                }
            }
        }
        if (cur_lead_id != 0) {
            prev_lead_id = cur_lead_id;
            g_phantom_x = cur_lead_x;
            g_phantom_y = cur_lead_y;
            g_phantom_until_ns = 0;      /* no phantom needed while we see the lead */
        } else if (prev_lead_id != 0 && g_phantom_until_ns == 0) {
            /* lost this tick: start a 1 s phantom hold */
            g_phantom_until_ns = now_ns() + 1000000000ull;
        }
        if (g_phantom_until_ns && now_ns() > g_phantom_until_ns) {
            g_phantom_until_ns = 0;
            prev_lead_id = 0;
        }

        /* Determine mode: HB watchdog can override to SAFE_STOP */
        uint32_t mode = g_mode_latest;
        if (HB_CHECK && g_last_hb_ns != 0) {
            uint64_t age_ns = now_ns() - g_last_hb_ns;
            if (age_ns > (uint64_t)GDN_HB_TIMEOUT_SUP_MS * 1000000ull) {
                mode = GDN_MODE_SAFE_STOP;
            }
        }
        uint32_t cmode = (mode == GDN_MODE_SAFE_STOP) ? GDN_CMODE_SAFE_STOP :
                         (mode == GDN_MODE_REDUCED)   ? GDN_CMODE_REDUCED   :
                                                        GDN_CMODE_NORMAL;

        /* Compute setpoint */
        float delta_cmd, accel_cmd;
        uint32_t flags;
        uint32_t phantom_until_ms = 0;
        if (g_phantom_until_ns) phantom_until_ms = (uint32_t)(g_phantom_until_ns / 1000000ull);
        uint32_t now_ms = (uint32_t)(now_ns() / 1000000ull);

        gdn_ctl_compute(&ego, &g_seg, cmode, &P,
                        g_phantom_x, g_phantom_y, phantom_until_ms,
                        now_ms, CTL_DT_MS,
                        &delta_cmd, &accel_cmd, &flags);

        /* Send to gplant */
        gdn_setpoint_t sp = {
            .hdr = { .type = GDN_MSG_SETPOINT, .version = GDN_PROTO_VERSION,
                     .size = sizeof(gdn_setpoint_t) },
            .steer_rad = delta_cmd, .accel_mps2 = accel_cmd, .tick = tick++,
        };
        /* Fire-and-forget via MsgSend (we care about EOK, but drop timing on
         * failure — the plant will fall back if we die or disconnect). */
        (void)MsgSend(g_plant_coid, &sp, sizeof sp, NULL, 0);
    }
    return 0;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    (void)procmgr_ability(0,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PATHSPACE,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PUBLIC_CHANNEL,
        PROCMGR_AID_EOL);

    if (init_shm_read() < 0) return 1;
    if (connect_plant() < 0) return 1;

    /* Public channel for commands + mode + heartbeats from gsup */
    name_attach_t *att = name_attach(NULL, GDN_NAME_CTL, 0);
    if (!att) { perror("name_attach ctrl"); return 1; }
    g_pub_chid = att->chid;

    /* Two command threads at base 90 */
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, SCHED_RR);
    struct sched_param sp90 = { .sched_priority = 90 };
    pthread_attr_setschedparam(&attr, &sp90);
    pthread_t c1, c2;
    pthread_create(&c1, &attr, cmd_thread, NULL);
    pthread_create(&c2, &attr, cmd_thread, NULL);
    pthread_attr_destroy(&attr);

    pthread_setschedparam(pthread_self(), SCHED_RR, &sp90);

    int rc = loop_main();
    g_run = 0;
    pthread_join(c1, NULL);
    pthread_join(c2, NULL);
    name_detach(att, 0);
    return rc;
}
