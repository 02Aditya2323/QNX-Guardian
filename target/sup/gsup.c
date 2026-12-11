/* Supervisor: perception + monitor are independent of AI-derived authority.
 * All cross-thread reads are bounded snapshots or atomics; no shared locks. */
#define _QNX_SOURCE
#include "gdn_evidence.h"
#include "gdn_road.h"
#include "gdn_rollout.h"
#include <signal.h>
static gdn_road_t road;
#ifndef GDN_SUP_PASSTHROUGH
#define PASSTHROUGH 0
#else
#define PASSTHROUGH 1
#endif
#ifndef GDN_NO_APP_SENDER_CHECK
#define SENDER_CHECK 1
#else
#define SENDER_CHECK 0
#endif
#ifndef GDN_NO_HB
#define HB_CHECK 1
#else
#define HB_CHECK 0
#endif
static volatile sig_atomic_t running = 1;
static void stop(int s) {
    (void)s;
    running = 0;
}
static int ch, heartbeat_ch, command_co, mode_co, ai_pid, ai_scoid = -1, ai_connected;
static uint32_t mode = 3, desired_mode = 1, mode_reason = 1, recovery_ok, proposal_generation;
static uint64_t last_hb, connected_at;
static gdn_plant_shm_t *truth, perceived_slot;
static uint32_t perc_rev;
static gdn_seg_t previous = {5, 1.75f, 120, 1.75f, 0, 1};
static gdn_log_t *decision_log, *monitor_log;

static int admin_ch;
static uint64_t cleared_contact, quarantine_until;
static unsigned reset_generation;
#include "gdn_validation.h"
static void *admin_thread(void *unused) {
    (void)unused;
    while (running) {
        union {
            gdn_hdr_t hdr;
            struct _pulse pulse;
        } m = {0};
        struct _msg_info info;
        int r = MsgReceive(admin_ch, &m, sizeof m, &info);
        if (r <= 0) {
            if (!r && m.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(m.pulse.scoid);
            continue;
        }
        struct _client_info client;
        if (ConnectClientInfo(info.scoid, &client, 0) < 0 || client.cred.euid != 0) {
            MsgError(r, EACCES);
            continue;
        }
        if (m.hdr.type == _IO_CONNECT) {
            MsgReply(r, EOK, NULL, 0);
            continue;
        }
        if (info.srcmsglen != sizeof m.hdr || m.hdr.size != sizeof m.hdr ||
            m.hdr.version != GDN_PROTO_VERSION) {
            MsgError(r, EBADMSG);
            continue;
        }
        if (m.hdr.type == GDN_CLEAR_CONTACT) {
            gdn_plant_shm_t s;
            if (!gdn_snapshot(truth, &s) || s.ego.v > .05f || s.active_contact) {
                MsgError(r, EBUSY);
                continue;
            }
            __atomic_store_n(&cleared_contact, s.contact_tick, __ATOMIC_RELEASE);
        } else if (m.hdr.type == GDN_CLEAR_QUARANTINE) {
            __atomic_store_n(&quarantine_until, 0, __ATOMIC_RELEASE);
            __atomic_add_fetch(&reset_generation, 1, __ATOMIC_RELEASE);
        } else {
            MsgError(r, EINVAL);
            continue;
        }
        MsgReply(r, EOK, NULL, 0);
    }
    return NULL;
}
static void *heartbeat_thread(void *unused) {
    (void)unused;
    while (running) {
        union {
            gdn_hdr_t hdr;
            struct _pulse pulse;
        } m = {0};
        struct _msg_info info;
        int rcvid = MsgReceive(heartbeat_ch, &m, sizeof m, &info);
        if (rcvid <= 0) {
            if (rcvid == 0 && m.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(m.pulse.scoid);
            continue;
        }
        int peer = __atomic_load_n(&ai_pid, __ATOMIC_ACQUIRE);
        if (!peer || info.pid != peer || !__atomic_load_n(&ai_connected, __ATOMIC_ACQUIRE)) {
            MsgError(rcvid, EACCES);
        } else if (m.hdr.type == _IO_CONNECT) {
            MsgReply(rcvid, EOK, NULL, 0);
        } else if (m.hdr.type == GDN_MSG_HEARTBEAT && m.hdr.version == GDN_PROTO_VERSION &&
                   m.hdr.size == sizeof m.hdr && info.srcmsglen == sizeof m.hdr) {
            __atomic_store_n(&last_hb, gdn_now(), __ATOMIC_RELEASE);
            MsgReply(rcvid, EOK, NULL, 0);
        } else {
            MsgError(rcvid, EBADMSG);
        }
    }
    return NULL;
}
static void *perception_thread(void *unused) {
    (void)unused;
    gdn_delay_t delay = {0};
    int timer = gdn_timer(100, 85);
    while (running) {
        struct _pulse p;
        if (MsgReceivePulse(timer, &p, sizeof p, NULL) < 0)
            continue;
        gdn_plant_shm_t s, out;
        if (gdn_snapshot(truth, &s) && gdn_perception(&delay, &s, &out)) {
            gdn_seq_write_begin(&perc_rev);
            perceived_slot = out;
            gdn_seq_write_end(&perc_rev);
        }
    }
    return NULL;
}
static uint32_t envelope(const gdn_plant_shm_t *s, int hysteresis) {
    gdn_obb_t corr;
    gdn_braking_corridor(s->ego.x, s->ego.y, s->ego.psi, s->ego.v, 0.6f, &corr);
    if (hysteresis) {
        /* Extend the forward edge by one metre. A lateral extension reaches
         * the parked sweeper in the loading bay and can keep the stop latched. */
        corr.hx += 0.5f;
        corr.c.x += 0.5f * cosf(s->ego.psi);
        corr.c.y += 0.5f * sinf(s->ego.psi);
    }
    float fx = s->ego.x + 3.5f * cosf(s->ego.psi), fy = s->ego.y + 3.5f * sinf(s->ego.psi);
    int reduced = 0;
    for (unsigned i = 0; i < s->n_actors; i++) {
        const gdn_actor_t *a = &s->actors[i];
        if (!a->type)
            continue;
        if (a->type == 3) {
            gdn_vec2_t p = {a->x, a->y};
            if (gdn_obb_disk_overlap(&corr, p, a->shape_l))
                return 3;
            /* Perception is delayed. Brake if a moving pedestrian can enter
             * the corridor during the response window. */
            if (a->v > 0.0f) {
                const float horizon = GDN_T_R;
                gdn_vec2_t end = {p.x + horizon * a->v * cosf(a->psi),
                                  p.y + horizon * a->v * sinf(a->psi)};
                if (gdn_obb_disk_sweep(&corr, p, end, a->shape_l))
                    return 3;
            }
            if (hypotf(a->x - fx, a->y - fy) <= GDN_PEDESTRIAN_REDUCE_RADIUS + (hysteresis ? 1 : 0))
                reduced = 1;
            float cw = GDN_CROSSWALK_X_MIN - fx;
            int near = gdn_ped_near_crosswalk(a->x, a->y);
            if (near && cw <= GDN_CROSSWALK_REDUCE_DISTANCE + (hysteresis ? 1 : 0) &&
                s->ego.x <= GDN_CROSSWALK_X_MAX)
                reduced = 1;
        } else {
            gdn_obb_t b;
            gdn_actor_obb(a->x, a->y, a->psi, a->shape_l, a->shape_w, &b);
            if (gdn_obb_overlap(&corr, &b))
                return 3;
        }
    }
    return reduced ? 2 : 1;
}
static void *monitor_thread(void *unused) {
    (void)unused;
    int timer = gdn_timer(50, 85);
    uint64_t clear_since = 0, seq = 0;
    uint32_t latched_generation = 0, last_mode = 3;
    int latched = 1;
    while (running) {
        struct _pulse p;
        if (MsgReceivePulse(timer, &p, sizeof p, NULL) < 0)
            continue;
        uint64_t now = gdn_now();
        gdn_plant_shm_t s = {0}, current = {0};
        int fresh = gdn_copy(&perc_rev, &perceived_slot, &s, sizeof s) && s.t_truth_ns &&
                    gdn_snapshot(truth, &current) && now < current.t_truth_ns + 100000000ull;
        if (fresh) {
            s.contact = current.contact;
            s.contact_tick = current.contact_tick;
            s.ego = current.ego;
            s.last_setpoint = current.last_setpoint;
        }
        uint32_t hazard = fresh ? envelope(&s, last_mode != 1) : 3, why = fresh ? 0 : 4;
        int live = __atomic_load_n(&ai_connected, __ATOMIC_ACQUIRE);
        uint64_t hb = __atomic_load_n(&last_hb, __ATOMIC_ACQUIRE);
        if (!live) {
            hazard = 3;
            why = 6;
        } else if (HB_CHECK && (!hb || now > hb + 500000000ull)) {
            hazard = 3;
            why = 2;
        } else if (hazard == 3)
            why = 7;
        static int previous_quarantine_phase;
        uint64_t until = __atomic_load_n(&quarantine_until, __ATOMIC_ACQUIRE);
        int quarantine_phase = until ? (now < until ? 1 : 2) : 0;
        if (previous_quarantine_phase != quarantine_phase) {
            fprintf(stderr, "quarantine phase=%d at %llu ns\n", quarantine_phase,
                    (unsigned long long)now);
            previous_quarantine_phase = quarantine_phase;
        }
        if (fresh) {
            float front = s.ego.x + GDN_VEH_FRONT_OH, line = s.signal_stop_x - front;
            float braking = gdn_d_req(s.ego.v);
            if (hazard < 3 && s.ego.v > gdn_zone_cap(&road, s.ego.x, front) + .3f) {
                hazard = gdn_zone_cap(&road, s.ego.x, front) < GDN_V_REDUCED ? 3 : 2;
                why = 14;
            }
            if (until && hazard < 3) {
                hazard = now < until ? 3 : 2;
                why = 18;
            }
            if (s.signal_state >= 2 && line >= 0 && line <= braking + 5 &&
                (s.signal_state == 3 || line >= s.ego.v * s.ego.v / (2 * GDN_A_B))) {
                hazard = 3;
                why = 15;
            }
            if (bus_gap(&s) <= braking + 5) {
                hazard = 3;
                why = 16;
            }
            if (contact_latched(&s)) {
                hazard = 3;
                why = 17;
            }
        }
        if (hazard == 3) {
            clear_since = 0;
            if (!latched)
                latched_generation = __atomic_load_n(&proposal_generation, __ATOMIC_ACQUIRE);
            latched = 1;
        } else if (!clear_since)
            clear_since = now;
        int clear = clear_since && now >= clear_since + 2000000000ull;
        int ready = clear && live && hb &&
                    now >= __atomic_load_n(&connected_at, __ATOMIC_ACQUIRE) + 1000000000ull;
        __atomic_store_n(&recovery_ok, ready, __ATOMIC_RELEASE);
        __atomic_store_n(&desired_mode, hazard == 3 ? 3 : hazard, __ATOMIC_RELEASE);
        if (latched && ready &&
            __atomic_load_n(&proposal_generation, __ATOMIC_ACQUIRE) > latched_generation)
            latched = 0;
        uint32_t next = latched ? 3 : hazard;
        if (next < last_mode && !clear)
            next = last_mode;
        if (next == 3 && why == 0)
            why = 8;
        __atomic_store_n(&mode, next, __ATOMIC_RELEASE);
        __atomic_store_n(&mode_reason, why, __ATOMIC_RELEASE);
        last_mode = next;
        gdn_mode_t m = {{GDN_MSG_MODE, GDN_PROTO_VERSION, sizeof m}, next, why};
        int sent = gdn_send(mode_co, &m, sizeof m, NULL, 0);
        float heartbeat_age_ms = !hb ? -1.0f : now < hb ? 0.0f : (float)(now - hb) / 1e6f;
        gdn_event_t ev = {
            .seq = ++seq,
            .t_ns = now,
            .kind = 2,
            .code = next,
            .pid = getpid(),
            .peer = __atomic_load_n(&ai_pid, __ATOMIC_ACQUIRE),
            .state_seq = current.state_seq,
            .cmd_id = why,
            .t_snapshot_ns = s.t_truth_ns,
            .duration_ns = sent < 0 ? 1 : 0,
            .data = {s.ego.x, s.ego.y, s.ego.v, (float)live, (float)ready, heartbeat_age_ms}};
        gdn_log_push(monitor_log, &ev, sizeof ev);
    }
    return NULL;
}
static uint32_t proposal_mode(void) {
    uint32_t current = __atomic_load_n(&mode, __ATOMIC_ACQUIRE);
    if (current == GDN_CMODE_SAFE_STOP && __atomic_load_n(&recovery_ok, __ATOMIC_ACQUIRE))
        return __atomic_load_n(&desired_mode, __ATOMIC_ACQUIRE);
    return current;
}

static void *authority_thread(void *unused) {
    (void)unused;
    uint64_t seq = 0;
    while (running) {
        union {
            gdn_proposal_t p;
            struct _pulse pulse;
            char bytes[256];
        } m = {0};
        struct _msg_info i;
        int r = MsgReceive(ch, &m, sizeof m, &i);
        if (r < 0)
            continue;
        if (!r) {
            if (m.pulse.code == _PULSE_CODE_DISCONNECT) {
                if (m.pulse.scoid == ai_scoid) {
#ifndef GDN_IGNORE_DISCONNECT
                    __atomic_store_n(&ai_connected, 0, __ATOMIC_RELEASE);
#endif
                    __atomic_store_n(&ai_pid, 0, __ATOMIC_RELEASE);
                    ai_scoid = -1;
                }
                ConnectDetach(m.pulse.scoid);
            }
            continue;
        }
        if (m.p.hdr.type == _IO_CONNECT) {
            MsgReply(r, EOK, NULL, 0);
            continue;
        }
        if (m.p.hdr.type <= _IO_MAX) {
            MsgError(r, ENOSYS);
            continue;
        }
        int peer = __atomic_load_n(&ai_pid, __ATOMIC_ACQUIRE);
        if (SENDER_CHECK && peer && i.pid != peer) {
            MsgError(r, EACCES);
            continue;
        }
        if (m.p.hdr.type == GDN_MSG_PROBE) {
            if (m.p.hdr.version != GDN_PROTO_VERSION || m.p.hdr.size != sizeof(gdn_hdr_t) ||
                i.srcmsglen != sizeof(gdn_hdr_t)) {
                MsgError(r, EBADMSG);
                continue;
            }
            if (!peer) {
                uint64_t now = gdn_now();
                ai_scoid = i.scoid;
                last_seq = 0;
                __atomic_store_n(&last_hb, now, __ATOMIC_RELEASE);
                __atomic_store_n(&connected_at, now, __ATOMIC_RELEASE);
                __atomic_store_n(&ai_pid, i.pid, __ATOMIC_RELEASE);
                __atomic_store_n(&ai_connected, 1, __ATOMIC_RELEASE);
            }
            MsgReply(r, EOK, NULL, 0);
            continue;
        }
        if (SENDER_CHECK && !peer) {
            MsgError(r, EACCES);
            continue;
        }
        uint64_t start = gdn_now();
        gdn_plant_shm_t s = {0}, current = {0};
        uint32_t rule = 0;
        if (i.srcmsglen != sizeof m.p || m.p.hdr.size != sizeof m.p)
            rule = 1;
        else if (m.p.hdr.type != GDN_MSG_PROPOSAL || m.p.hdr.version != GDN_PROTO_VERSION)
            rule = 2;
        else if (!gdn_copy(&perc_rev, &perceived_slot, &s, sizeof s) || !s.t_truth_ns ||
                 !gdn_snapshot(truth, &current) || start > current.t_truth_ns + 100000000ull)
            rule = 8;
        if (current.t_truth_ns) {
            s.contact = current.contact;
            s.contact_tick = current.contact_tick;
            s.ego = current.ego;
            s.last_setpoint = current.last_setpoint;
        }
        uint32_t effective = proposal_mode();
        gdn_command_t c = translate(&m.p, &s);
        /* K-SUP knockout: forward any well-formed proposal without the
         * maneuver rules (V3-V19) or rollout. Format/freshness (1, 2, 8) stay. */
        if (!rule && !PASSTHROUGH)
            rule = validate(&m.p, &s, &c, effective);
        if (!rule && !PASSTHROUGH && m.p.action != GDN_ACT_STOP) {
            /* The late rollout branch switches at 190 ms. Leave 50 ms for
             * delivery and one 10 ms controller period after validation. */
            if (gdn_now() > current.t_truth_ns + 130000000ull)
                rule = 7;
            else if (!gdn_snapshot(truth, &current))
                rule = 7;
            else if (contact_latched(&current))
                rule = 17;
            else if ((rule = road_rule(&m.p, &current)) != 0) { /* world changed during rollout */
            } else if (proposal_mode() != effective ||
                       !__atomic_load_n(&ai_connected, __ATOMIC_ACQUIRE))
                rule = 8;
        }
        gdn_decision_t dec = {0, rule, 0};
        if (!rule) {
            int sent = gdn_send(command_co, &c, sizeof c, NULL, 0);
            if (sent < 0) {
                dec.rule_id = 13;
                rule = 13;
            } else {
                dec.accepted = 1;
                dec.cmd_id = c.cmd_id;
                previous = (gdn_seg_t){c.x0, c.y0, c.x1, c.y1, c.v_max, 1};
                __atomic_fetch_add(&proposal_generation, 1, __ATOMIC_RELEASE);
            }
        }
        gdn_event_t ev = {.seq = ++seq,
                          .t_ns = start,
                          .kind = 3,
                          .code = rule,
                          .pid = getpid(),
                          .peer = i.pid,
                          .state_seq = m.p.state_seq_seen,
                          .cmd_id = dec.cmd_id,
                          .t_snapshot_ns = s.t_truth_ns,
                          .duration_ns = gdn_now() - start,
                          .data = {m.p.x_target, m.p.y_target, m.p.speed, c.x0, c.y0, c.x1, c.y1,
                                   (float)m.p.action}};
        static uint64_t rejects[5];
        static unsigned cursor, seen_generation;
        unsigned generation = __atomic_load_n(&reset_generation, __ATOMIC_ACQUIRE);
        if (generation != seen_generation) {
            memset(rejects, 0, sizeof rejects);
            seen_generation = generation;
        }
        if (rule && rule != 13 && !__atomic_load_n(&quarantine_until, __ATOMIC_ACQUIRE)) {
            rejects[cursor] = start;
            cursor = (cursor + 1) % 5;
            if (rejects[cursor] && start - rejects[cursor] <= 2000000000ull) {
                __atomic_store_n(&quarantine_until, start + 10000000000ull, __ATOMIC_RELEASE);
                fprintf(stderr, "quarantine entered at %llu ns\n", (unsigned long long)start);
            }
        }
        gdn_log_push(decision_log, &ev, sizeof ev);
        MsgReply(r, EOK, &dec, sizeof dec);
    }
    return NULL;
}
int main(void) {
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    if (gdn_load_road(&road, getenv("GDN_PLANT_SCENARIO")))
        return 1;
    truth = gdn_shm(GDN_SHM_PLANT, sizeof *truth, 0);
    if (!truth)
        return 1;
    command_co = name_open(GDN_NAME_CTL, 0);
    mode_co = name_open(GDN_NAME_CTL, 0);
    if (command_co < 0 || mode_co < 0) {
        perror("supervisor controller connect");
        return 1;
    }
    decision_log = gdn_log_open("/gdn_log_decisions", 1024, sizeof(gdn_event_t), 1);
    monitor_log = gdn_log_open("/gdn_log_monitor", 8192, sizeof(gdn_event_t), 1);
    if (!decision_log || !monitor_log || gdn_priority(85))
        return 1;
    name_attach_t *a = name_attach(NULL, GDN_NAME_SUP, 0);
    if (!a) {
        perror("supervisor name_attach");
        return 1;
    }
    ch = a->chid;
    name_attach_t *heartbeat = name_attach(NULL, GDN_NAME_SUP_HB, 0);
    if (!heartbeat) {
        perror("supervisor heartbeat name_attach");
        return 1;
    }
    heartbeat_ch = heartbeat->chid;
    name_attach_t *admin = name_attach(NULL, GDN_NAME_ADMIN, 0);
    if (!admin) {
        perror("admin attach");
        return 1;
    }
    admin_ch = admin->chid;
    pthread_t op, tp, tm, ta, th;
    if (gdn_thread(&op, admin_thread, NULL, 85))
        return 1;
    if (gdn_thread(&tp, perception_thread, NULL, 85) || gdn_thread(&tm, monitor_thread, NULL, 85) ||
        gdn_thread(&ta, authority_thread, NULL, 85) || gdn_thread(&th, heartbeat_thread, NULL, 85))
        return 1;
    fprintf(stderr, "[gsup] ready pid=%d chid=%d\n", getpid(), ch);
    while (running)
        sleep(1);
    return 0;
}
