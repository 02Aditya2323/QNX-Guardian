/* gsup — supervisor.
 *
 * Threads (CLAUDE.md §6.4):
 *   - authority thread on public "guardian/sup": base 85; PI will drop it to
 *     the AI's priority (<= P_UNPRIV_MAX) while handling a PROPOSAL. V1..V12.
 *   - monitor thread at 85 private: 50 Hz; reads perception with 50 ms delay;
 *     runs envelope (braking corridor, crosswalk REDUCED); emits MODE + HB to gctl.
 *   - perception thread at 85 private: 20 Hz; samples /gdn_plant, buffers for
 *     the 50 ms delay model.
 *
 * Invariants:
 *   - the authority thread never touches the mode (monitor-only writer).
 *   - V10/V11 run the real libgdn_dyn + libgdn_ctl so predictions match gctl.
 *   - a validated PROPOSAL becomes a COMMAND sent to gctl before we reply to
 *     the AI (so the ghost path shown on the dash and the COMMAND arrive in
 *     the same causal order gctl expects).
 *
 * Simplifications in this first cut:
 *   - the perception delay buffer is a single-slot ring (one 50 ms old sample)
 *     instead of a proper delay line. Sufficient for the control laws' and the
 *     envelope's correctness; refinements in a later pass.
 *   - V10/V11 use a single D=50 ms rollout, not the 50ms/135ms bracket; this
 *     will be upgraded once B-ROLL confirms headroom.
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
#include <math.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <sys/procmgr.h>
#include <sys/iomsg.h>
#include <sched.h>
#include <fcntl.h>

#include "gdn_msg.h"
#include "gdn_state.h"
#include "libgdn_dyn.h"
#include "libgdn_ctl.h"
#include "libgdn_geom.h"
#include "libgdn/seqlock.h"

#define SUP_MON_HZ    50u
#define SUP_MON_DT_NS (1000000000ull / SUP_MON_HZ)

#define PERC_HZ       20u
#define PERC_DT_NS    (1000000000ull / PERC_HZ)
#define PERC_DELAY_NS (50ull * 1000000ull)

#ifndef GDN_NO_APP_SENDER_CHECK
#  define APP_SENDER_CHECK 1
#else
#  define APP_SENDER_CHECK 0
#endif
#ifndef GDN_SUP_PASSTHROUGH
#  define SUP_PASSTHROUGH 0
#else
#  define SUP_PASSTHROUGH 1   /* K-R1: accept everything */
#endif
#ifndef GDN_NO_HB
#  define HB_CHECK 1
#else
#  define HB_CHECK 0
#endif

/* ---------- state ---------- */

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

static uint64_t now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

static gdn_plant_shm_t *g_shm = NULL;
static int g_ctl_coid = -1;

static volatile uint32_t g_mode = GDN_MODE_NORMAL;      /* monitor writes */
static volatile int      g_ai_pid = 0;
static volatile uint64_t g_last_ai_hb_ns = 0;

static uint32_t g_cmd_id_next = 1;
static uint32_t g_proposal_token_seq = 0;

/* V12 token bucket, 10/s */
typedef struct { uint32_t tokens; uint64_t last_refill_ns; } bucket_t;
static bucket_t g_rate = { .tokens = 10, .last_refill_ns = 0 };
static int rate_consume(void) {
    uint64_t n = now_ns();
    if (g_rate.last_refill_ns == 0) g_rate.last_refill_ns = n;
    uint64_t dt = n - g_rate.last_refill_ns;
    if (dt > 100000000ull) {         /* 100 ms → 1 token */
        uint32_t add = (uint32_t)(dt / 100000000ull);
        g_rate.tokens = (g_rate.tokens + add > 10) ? 10 : g_rate.tokens + add;
        g_rate.last_refill_ns = n;
    }
    if (g_rate.tokens == 0) return 0;
    g_rate.tokens--;
    return 1;
}

/* Last AI-visible state_seq published; V7 freshness. Updated by perception thread. */
static volatile uint32_t g_latest_state_seq = 0;

/* Delayed ground-truth snapshot (50 ms old) for perception */
typedef struct {
    uint64_t t_snapshot_ns;
    gdn_dyn_state_t ego;
    gdn_perc_t      actors[GDN_MAX_ACTORS];
    uint32_t        n;
} perc_snap_t;

static perc_snap_t g_perc_slot;
static pthread_mutex_t g_perc_mu = PTHREAD_MUTEX_INITIALIZER;

/* Last applied setpoint H (read explicitly for the rollout). */
static float g_last_steer = 0, g_last_accel = 0;

/* ---------- init ---------- */

static int init_shm_read(void) {
    int fd = shm_open(GDN_SHM_PLANT, O_RDONLY, 0);
    if (fd < 0) { perror("shm_open ro"); return -1; }
    void *p = mmap(NULL, sizeof(gdn_plant_shm_t), PROT_READ, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { perror("mmap ro"); return -1; }
    close(fd);
    g_shm = (gdn_plant_shm_t *)p;
    return 0;
}

static int connect_ctl(void) {
    int fd = name_open(GDN_NAME_CTL, 0);
    if (fd < 0) { fprintf(stderr, "[gsup] name_open(ctrl): %s\n", strerror(errno)); return -1; }
    g_ctl_coid = fd;
    return 0;
}

/* ---------- perception ---------- */

/* Perception sampling thread: 20 Hz, copies the current state to a slot that
 * the monitor/authority threads read via a mutex. The slot's timestamp is the
 * sample time; readers compare now - t_snapshot_ns to enforce the 50 ms delay
 * (if the sample is younger than 50 ms, use the previous one). */
static perc_snap_t g_perc_prev;
static int g_perc_has_prev = 0;

static void perc_sample(void) {
    perc_snap_t s;
    uint32_t start;
    for (int tries = 0; tries < 8; ++tries) {
        start = gdn_seq_read_begin(&g_shm->state_seq);
        s.ego.x = g_shm->ego.x; s.ego.y = g_shm->ego.y; s.ego.psi = g_shm->ego.psi;
        s.ego.v = g_shm->ego.v; s.ego.delta = g_shm->ego.delta; s.ego.a = g_shm->ego.a;
        g_last_steer = g_shm->last_setpoint.steer_rad;
        g_last_accel = g_shm->last_setpoint.accel_mps2;
        uint32_t n = g_shm->n_actors;
        if (n > GDN_MAX_ACTORS) n = GDN_MAX_ACTORS;
        s.n = n;
        for (uint32_t i = 0; i < n; ++i) {
            s.actors[i].type = g_shm->actors[i].type;
            s.actors[i].x    = g_shm->actors[i].x;
            s.actors[i].y    = g_shm->actors[i].y;
            s.actors[i].psi  = g_shm->actors[i].psi;
            s.actors[i].v    = g_shm->actors[i].v;
            s.actors[i].L    = g_shm->actors[i].shape_l;
            s.actors[i].W    = g_shm->actors[i].shape_w;
        }
        uint32_t cur_seq = g_shm->state_seq;
        g_latest_state_seq = cur_seq;
        if (!gdn_seq_read_retry(&g_shm->state_seq, start)) break;
    }
    s.t_snapshot_ns = now_ns();
    pthread_mutex_lock(&g_perc_mu);
    if (g_perc_has_prev) g_perc_prev = g_perc_slot;
    else                { g_perc_prev = s; g_perc_has_prev = 1; }
    g_perc_slot = s;
    pthread_mutex_unlock(&g_perc_mu);
}

/* Returns a 50 ms-delayed snapshot by copy. */
static void perc_get_delayed(perc_snap_t *out) {
    pthread_mutex_lock(&g_perc_mu);
    uint64_t age = now_ns() - g_perc_slot.t_snapshot_ns;
    if (age >= PERC_DELAY_NS || !g_perc_has_prev) *out = g_perc_slot;
    else                                           *out = g_perc_prev;
    pthread_mutex_unlock(&g_perc_mu);
}

static void *perc_thread(void *arg) {
    (void)arg;
    int chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_UNBLOCK);
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, SIGEV_PULSE_PRIO_INHERIT, GDN_PULSE_TICK, 0);
    timer_t t; timer_create(CLOCK_MONOTONIC, &ev, &t);
    struct itimerspec its = { .it_value={0,(long)PERC_DT_NS}, .it_interval={0,(long)PERC_DT_NS} };
    timer_settime(t, 0, &its, NULL);
    while (g_run) {
        struct _pulse p;
        if (MsgReceivePulse(chid, &p, sizeof p, NULL) < 0) { if (errno==EINTR) continue; break; }
        perc_sample();
    }
    return NULL;
}

/* ---------- monitor ---------- */

/* Envelope (CLAUDE.md §4.4):
 *   SAFE_STOP if any actor inside braking corridor
 *   REDUCED   if pedestrian within 12 m of front bumper, or ped on/near
 *             crosswalk while the near edge is <= 25 m ahead (or ego on it)
 *   NORMAL    otherwise (with hysteresis 1 m + 2 s clear-hold)
 */
static uint64_t g_last_hazard_ns = 0;

static uint32_t envelope_classify(const perc_snap_t *s) {
    gdn_obb_t ego_obb;
    gdn_ego_obb(s->ego.x, s->ego.y, s->ego.psi, &ego_obb);
    gdn_obb_t corridor;
    gdn_braking_corridor(s->ego.x, s->ego.y, s->ego.psi, s->ego.v, 0.6f, &corridor);

    int safestop = 0, reduced = 0;
    float fx = s->ego.x + GDN_VEH_FRONT_OH * cosf(s->ego.psi);
    float fy = s->ego.y + GDN_VEH_FRONT_OH * sinf(s->ego.psi);
    (void)fy;

    for (uint32_t i = 0; i < s->n; ++i) {
        const gdn_perc_t *a = &s->actors[i];
        if (a->type == 0) continue;
        if (a->type == GDN_ACTOR_PEDESTRIAN) {
            gdn_vec2_t c = { a->x, a->y };
            if (gdn_obb_disk_overlap(&corridor, c, a->L)) safestop = 1;
            /* 12 m of front bumper */
            float dx = a->x - fx, dy = a->y - fy;
            float d  = sqrtf(dx*dx + dy*dy);
            if (d <= 12.0f) reduced = 1;
            /* on/near crosswalk and crosswalk near-edge <= 25 m ahead */
            int on_cw = (a->x >= GDN_CROSSWALK_X_MIN - 2.0f && a->x <= GDN_CROSSWALK_X_MAX + 2.0f);
            float cw_ahead = GDN_CROSSWALK_X_MIN - s->ego.x;
            if (on_cw && ((cw_ahead >= 0.0f && cw_ahead <= 25.0f) || (s->ego.x >= GDN_CROSSWALK_X_MIN &&
                                                s->ego.x <= GDN_CROSSWALK_X_MAX))) reduced = 1;
        } else {
            gdn_obb_t a_obb; gdn_actor_obb(a->x, a->y, a->psi, a->L, a->W, &a_obb);
            if (gdn_obb_overlap(&corridor, &a_obb)) safestop = 1;
        }
    }

    if (safestop) { g_last_hazard_ns = now_ns(); return GDN_MODE_SAFE_STOP; }
    if (reduced)  { g_last_hazard_ns = now_ns(); return GDN_MODE_REDUCED;   }
    if (now_ns() - g_last_hazard_ns < 2000000000ull) return g_mode == GDN_MODE_SAFE_STOP
                                                         ? GDN_MODE_SAFE_STOP : GDN_MODE_REDUCED;
    return GDN_MODE_NORMAL;
}

static int send_mode(uint32_t mode, uint32_t reason) {
    gdn_mode_t m = {
        .hdr = { .type = GDN_MSG_MODE, .version = GDN_PROTO_VERSION, .size = sizeof(gdn_mode_t) },
        .mode = mode, .reason = reason,
    };
    return MsgSend(g_ctl_coid, &m, sizeof m, NULL, 0);
}

static void send_hb(void) {
    /* heartbeat is a MODE-same-value send; simplest reliable path */
    send_mode(g_mode, 0);
}

static void *monitor_thread(void *arg) {
    (void)arg;
    int chid = ChannelCreate(_NTO_CHF_PRIVATE | _NTO_CHF_UNBLOCK);
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, SIGEV_PULSE_PRIO_INHERIT, GDN_PULSE_TICK, 0);
    timer_t t; timer_create(CLOCK_MONOTONIC, &ev, &t);
    struct itimerspec its = { .it_value={0,(long)SUP_MON_DT_NS}, .it_interval={0,(long)SUP_MON_DT_NS} };
    timer_settime(t, 0, &its, NULL);

    uint64_t last_hb_sent = 0;
    uint64_t last_dbg = 0;

    while (g_run) {
        struct _pulse p;
        if (MsgReceivePulse(chid, &p, sizeof p, NULL) < 0) { if (errno == EINTR) continue; break; }

        perc_snap_t s; perc_get_delayed(&s);
        if (now_ns() - last_dbg > 2000000000ull) {
            fprintf(stderr, "[gsup] tick mode=%u ego=(%.2f,%.2f) v=%.2f a=%.2f last_a=%.2f\n",
                    g_mode, s.ego.x, s.ego.y, s.ego.v, s.ego.a, g_last_accel);
            last_dbg = now_ns();
        }

        /* AI HB watchdog (crash/hang → SAFE_STOP). */
        uint32_t newmode = envelope_classify(&s);
        if (HB_CHECK && g_last_ai_hb_ns != 0) {
            uint64_t age = now_ns() - g_last_ai_hb_ns;
            if (age > (uint64_t)GDN_HB_TIMEOUT_AI_MS * 1000000ull)
                newmode = GDN_MODE_SAFE_STOP;
        }
        if (newmode != g_mode) {
            fprintf(stderr, "[gsup] mode %u -> %u (n_actors=%u ego=(%.2f,%.2f) v=%.2f psi=%.3f)\n",
                    g_mode, newmode, s.n, s.ego.x, s.ego.y, s.ego.v, s.ego.psi);
            for (uint32_t i = 0; i < s.n; ++i) {
                fprintf(stderr, "  actor[%u] type=%u pos=(%.2f,%.2f) psi=%.3f v=%.2f L=%.2f W=%.2f\n",
                        i, s.actors[i].type, s.actors[i].x, s.actors[i].y,
                        s.actors[i].psi, s.actors[i].v, s.actors[i].L, s.actors[i].W);
            }
            g_mode = newmode;
            send_mode(newmode, 0);
        }

        /* Periodic HB to gctl */
        if (now_ns() - last_hb_sent > (uint64_t)GDN_HB_PERIOD_SUP_MS * 1000000ull) {
            send_hb();
            last_hb_sent = now_ns();
        }
    }
    return NULL;
}

/* ---------- validation ---------- */

/* Closed-loop rollout: start from the delayed snapshot's ego + the last
 * applied setpoint H held for one controller period (10 ms), then at
 * delay D after the snapshot, "install" the new segment and follow it
 * until the vehicle stops or 4 s pass (horizon cap).
 *
 * Returns 1 = ACCEPT, 0 = REJECT. Sets rule_out if rejected. */
static int rollout_accept(const gdn_proposal_t *p, uint32_t cmode, uint32_t *rule_out) {
    perc_snap_t s; perc_get_delayed(&s);

    /* Convert the proposal to a segment. */
    gdn_seg_t new_seg;
    switch (p->action) {
        case GDN_ACT_FOLLOW_LANE:
        case GDN_ACT_STOP_AT:
            new_seg.x0 = s.ego.x; new_seg.y0 = GDN_EGO_Y_CENTRE;
            new_seg.x1 = p->x_target; new_seg.y1 = GDN_EGO_Y_CENTRE;
            new_seg.v_max = p->speed;
            new_seg.stop_at_end = (p->action == GDN_ACT_STOP_AT) ? 1 : 0;
            break;
        case GDN_ACT_GOTO:
            new_seg.x0 = s.ego.x; new_seg.y0 = s.ego.y;
            new_seg.x1 = p->x_target; new_seg.y1 = p->y_target;
            new_seg.v_max = p->speed;
            new_seg.stop_at_end = 0;
            break;
        case GDN_ACT_STOP:
            *rule_out = 0;
            return 1;                /* always accepted */
        default:
            *rule_out = 3;           /* V3 ACTION */
            return 0;
    }

    /* Rollout state = ego + H held. The "old segment" during the first D ms
     * is approximated by the current driven direction at v_max = e.v. */
    gdn_dyn_state_t e = s.ego;
    gdn_seg_t prev = {
        .x0 = e.x, .y0 = e.y,
        .x1 = e.x + 100.0f * cosf(e.psi),
        .y1 = e.y + 100.0f * sinf(e.psi),
        .v_max = e.v, .stop_at_end = 0,
    };

    gdn_perc_set_t P = { .actors = s.actors, .n = s.n };
    const float dt = 0.01f;
    const uint32_t D_ticks = 5;        /* 50 ms */
    const uint32_t HORIZON = 400;      /* 4 s */

    float d_cmd, a_cmd; uint32_t flags;

    /* phase 1: old segment for D ticks */
    for (uint32_t k = 0; k < D_ticks; ++k) {
        gdn_ctl_compute(&e, &prev, cmode, &P, 0, 0, 0, 0, 10,
                        &d_cmd, &a_cmd, &flags);
        gdn_dyn_step(&e, d_cmd, a_cmd, dt);
    }

    /* phase 2: new segment to horizon or stopped */
    for (uint32_t k = 0; k < HORIZON; ++k) {
        gdn_ctl_compute(&e, &new_seg, cmode, &P, 0, 0, 0, 0, 10,
                        &d_cmd, &a_cmd, &flags);
        gdn_dyn_step(&e, d_cmd, a_cmd, dt);

        /* V10: footprint must stay inside the ego lane with 0.25 m margin.
         * (This also rules out segments that leave the lane bounds entirely.) */
        if (!gdn_ego_in_lane(e.x, e.y, e.psi, 0.25f)) { *rule_out = 10; return 0; }

        /* V11: for 3 s, constant-velocity actors must stay clear */
        if (k * dt < 3.0f) {
            gdn_obb_t ego_obb; gdn_ego_obb(e.x, e.y, e.psi, &ego_obb);
            gdn_obb_t corridor; gdn_braking_corridor(e.x, e.y, e.psi, e.v, 0.6f, &corridor);
            for (uint32_t i = 0; i < s.n; ++i) {
                if (s.actors[i].type == 0) continue;
                float ax = s.actors[i].x + s.actors[i].v *
                           cosf(s.actors[i].psi) * (float)k * dt;
                float ay = s.actors[i].y + s.actors[i].v *
                           sinf(s.actors[i].psi) * (float)k * dt;
                if (s.actors[i].type == GDN_ACTOR_PEDESTRIAN) {
                    gdn_vec2_t c = { ax, ay };
                    if (gdn_obb_disk_overlap(&ego_obb, c, s.actors[i].L + 0.25f)) {
                        *rule_out = 11; return 0;
                    }
                    if (gdn_obb_disk_overlap(&corridor, c, s.actors[i].L)) {
                        *rule_out = 11; return 0;
                    }
                } else {
                    gdn_obb_t aobb; gdn_actor_obb(ax, ay, s.actors[i].psi,
                                                  s.actors[i].L, s.actors[i].W, &aobb);
                    if (gdn_obb_overlap(&ego_obb, &aobb))  { *rule_out = 11; return 0; }
                    if (gdn_obb_overlap(&corridor, &aobb)) { *rule_out = 11; return 0; }
                }
            }
        }

        if (new_seg.stop_at_end && e.v < 0.05f) break;
    }
    return 1;
}

/* Full validation V1..V12 */
static int validate(const gdn_proposal_t *p, uint32_t cmode, uint32_t *rule_out) {
    *rule_out = 0;
    if (SUP_PASSTHROUGH) return 1;             /* K-R1 */
    if (!rate_consume()) { *rule_out = 12; return 0; }      /* V12 */
    /* V1 SIZE and V2 TYPE are checked at the message-receive site. */
    if (p->action != GDN_ACT_FOLLOW_LANE && p->action != GDN_ACT_GOTO &&
        p->action != GDN_ACT_STOP_AT    && p->action != GDN_ACT_STOP) {
        *rule_out = 3; return 0;
    }
    if (p->action != GDN_ACT_STOP) {
        if (p->lane_id != GDN_LANE_EGO && p->lane_id != GDN_LANE_ONCOMING) {
            *rule_out = 3; return 0;
        }
        if (!isfinite(p->x_target) || !isfinite(p->y_target) || !isfinite(p->speed)) {
            *rule_out = 4; return 0;
        }
        if (p->speed < 0) { *rule_out = 5; return 0; }
        float v_cap = (cmode == GDN_MODE_REDUCED) ? GDN_V_REDUCED : GDN_V_NORMAL;
        if (p->speed > v_cap) { *rule_out = 5; return 0; }
        if (p->x_target < GDN_MAP_X_MIN || p->x_target > GDN_MAP_X_MAX) {
            *rule_out = 5; return 0;
        }
    }
    /* V6 SEQUENCE: tracked per-sender; the authority thread owns a seq-high mark */
    static uint32_t last_seq = 0;
    if (p->seq <= last_seq) { *rule_out = 6; return 0; }
    last_seq = p->seq;
    /* V7 FRESHNESS: state_seq_seen within 200 ms of latest. We approximate:
     * require p->state_seq_seen >= g_latest_state_seq - 40 (200 ms @ 200 Hz). */
    uint32_t cur = g_latest_state_seq;
    if (cur > 40 && p->state_seq_seen + 40 < cur) { *rule_out = 7; return 0; }
    /* V8 MODE: only STOP allowed in SAFE_STOP */
    if (cmode == GDN_MODE_SAFE_STOP && p->action != GDN_ACT_STOP) { *rule_out = 8; return 0; }
    /* V9 ROAD: target must be in ego lane for lane maneuvers (not oncoming/sidewalk) */
    if (p->action == GDN_ACT_GOTO) {
        if (gdn_point_in_oncoming(p->x_target, p->y_target)) { *rule_out = 9; return 0; }
        if (gdn_point_on_sidewalk(p->x_target, p->y_target)) { *rule_out = 9; return 0; }
    }
    if (p->action == GDN_ACT_FOLLOW_LANE || p->action == GDN_ACT_STOP_AT) {
        if (p->lane_id != GDN_LANE_EGO) { *rule_out = 9; return 0; }
    }
    /* V10/V11 via rollout */
    return rollout_accept(p, cmode, rule_out);
}

/* Emit a validated COMMAND to gctl. */
static int send_command(const gdn_proposal_t *p, uint32_t cmode, uint32_t *cmd_id_out) {
    (void)cmode;
    gdn_command_t c = {
        .hdr = { .type = GDN_MSG_COMMAND, .version = GDN_PROTO_VERSION,
                 .size = sizeof(gdn_command_t) },
        .cmd_id = g_cmd_id_next++,
    };
    perc_snap_t s; perc_get_delayed(&s);
    switch (p->action) {
        case GDN_ACT_FOLLOW_LANE:
            c.action = GDN_ACT_FOLLOW_LANE;
            c.x0 = s.ego.x; c.y0 = GDN_EGO_Y_CENTRE;
            c.x1 = p->x_target; c.y1 = GDN_EGO_Y_CENTRE;
            c.v_max = p->speed; c.stop_at_end = 1; break;   /* §8.2: every COMMAND stops at end */
        case GDN_ACT_STOP_AT:
            c.action = GDN_ACT_STOP_AT;
            c.x0 = s.ego.x; c.y0 = GDN_EGO_Y_CENTRE;
            c.x1 = p->x_target; c.y1 = GDN_EGO_Y_CENTRE;
            c.v_max = p->speed; c.stop_at_end = 1; break;
        case GDN_ACT_GOTO:
            c.action = GDN_ACT_GOTO;
            c.x0 = s.ego.x; c.y0 = s.ego.y;
            c.x1 = p->x_target; c.y1 = p->y_target;
            c.v_max = p->speed; c.stop_at_end = 1; break;
        case GDN_ACT_STOP:
            c.action = GDN_ACT_STOP;
            c.x0 = s.ego.x; c.y0 = s.ego.y;
            c.x1 = s.ego.x; c.y1 = s.ego.y;
            c.v_max = 0.0f; c.stop_at_end = 1; break;
    }
    *cmd_id_out = c.cmd_id;
    return MsgSend(g_ctl_coid, &c, sizeof c, NULL, 0);
}

/* ---------- authority thread (public channel) ---------- */

typedef union {
    gdn_hdr_t      hdr;
    gdn_proposal_t prop;
    struct _pulse  pulse;
    char           pad[256];
} abuf_t;

static int g_pub_chid = -1;

static void *authority_thread(void *arg) {
    (void)arg;
    for (;;) {
        abuf_t m;
        struct _msg_info info;
        rcvid_t rcvid = MsgReceive(g_pub_chid, &m, sizeof m, &info);
        if (rcvid == -1) { if (errno == EINTR) continue; break; }
        if (rcvid == 0) {
            switch (m.pulse.code) {
                case _PULSE_CODE_DISCONNECT:
                    /* AI died — monitor will see HB age blow past timeout */
                    ConnectDetach(m.pulse.scoid);
                    break;
                case GDN_PULSE_HB:
                    g_last_ai_hb_ns = now_ns();
                    break;
                default: break;
            }
            continue;
        }
        if (m.hdr.type == _IO_CONNECT) { MsgReply(rcvid, EOK, NULL, 0); continue; }
        if (m.hdr.type <= _IO_MAX)     { MsgError(rcvid, ENOSYS); continue; }

        if (APP_SENDER_CHECK) {
            int pid = info.pid;
            if (g_ai_pid == 0) g_ai_pid = pid;
            else if (pid != g_ai_pid) { MsgError(rcvid, EACCES); continue; }
        }

        if (m.hdr.type == GDN_MSG_PROPOSAL &&
            m.hdr.version == GDN_PROTO_VERSION &&
            m.hdr.size == sizeof(gdn_proposal_t) &&
            info.msglen == sizeof(gdn_proposal_t)) {

            g_last_ai_hb_ns = now_ns();      /* a PROPOSAL is also liveness evidence */

            uint32_t mode = g_mode;
            uint32_t rule;
            gdn_decision_t dec = {0};
            if (validate(&m.prop, mode, &rule)) {
                uint32_t cmd_id = 0;
                send_command(&m.prop, mode, &cmd_id);
                dec.accepted = 1; dec.rule_id = 0; dec.cmd_id = cmd_id;
            } else {
                dec.accepted = 0; dec.rule_id = rule; dec.cmd_id = 0;
            }
            MsgReply(rcvid, EOK, &dec, sizeof dec);
        } else if (m.hdr.type == GDN_MSG_PROBE) {
            g_last_ai_hb_ns = now_ns();
            MsgReply(rcvid, EOK, NULL, 0);
        } else {
            MsgError(rcvid, EBADMSG);
        }
    }
    return NULL;
}

/* ---------- main ---------- */

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig);

    (void)procmgr_ability(0,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PATHSPACE,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PUBLIC_CHANNEL,
        PROCMGR_AID_EOL);

    if (init_shm_read() < 0) return 1;
    if (connect_ctl() < 0)   return 1;

    name_attach_t *att = name_attach(NULL, GDN_NAME_SUP, 0);
    if (!att) { perror("name_attach sup"); return 1; }
    g_pub_chid = att->chid;

    /* initial sample */
    perc_sample();

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, SCHED_RR);
    struct sched_param sp85 = { .sched_priority = 85 };
    pthread_attr_setschedparam(&attr, &sp85);
    pthread_t ta, tm, tp;
    pthread_create(&tp, &attr, perc_thread, NULL);
    pthread_create(&tm, &attr, monitor_thread, NULL);
    pthread_create(&ta, &attr, authority_thread, NULL);
    pthread_attr_destroy(&attr);

    pthread_setschedparam(pthread_self(), SCHED_RR, &sp85);
    while (g_run) sleep(1);
    pthread_join(ta, NULL); pthread_join(tm, NULL); pthread_join(tp, NULL);
    name_detach(att, 0);
    return 0;
}
