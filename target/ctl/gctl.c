/* 100 Hz safety loop and two independent public receive threads. No lock is
 * shared with the loop; bounded copies retain the last complete command. */
#define _QNX_SOURCE
#include "gdn_evidence.h"
#include <signal.h>
static volatile sig_atomic_t running = 1;
static void stop(int s) {
    (void)s;
    running = 0;
}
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
static int ch, plant, owner_pid, owner_scoid = -1;
static uint32_t writer, cmd_rev, mode = GDN_MODE_SAFE_STOP, reason = 1;
static uint64_t hb, receives;
static gdn_command_t mailbox;
static gdn_log_t *loop_log, *rxlogs[2];
static void *receiver(void *arg) {
    int index = (int)(intptr_t)arg;
    uint64_t seq = 0;
    while (running) {
        union {
            gdn_command_t c;
            gdn_mode_t mode;
            struct _pulse pulse;
            char bytes[256];
        } m = {0};
        struct _msg_info i;
        int r = MsgReceive(ch, &m, sizeof m, &i);
        if (r < 0)
            continue;
        if (!r) {
            if (m.pulse.code == _PULSE_CODE_DISCONNECT) {
#ifndef GDN_IGNORE_DISCONNECT
                if (m.pulse.scoid == owner_scoid) {
                    __atomic_store_n(&mode, GDN_MODE_SAFE_STOP, __ATOMIC_RELEASE);
                    __atomic_store_n(&reason, 3, __ATOMIC_RELEASE);
                }
#endif
                ConnectDetach(m.pulse.scoid);
            }
            continue;
        }
        if (m.c.hdr.type == _IO_CONNECT) {
            MsgReply(r, EOK, NULL, 0);
            continue;
        }
        if (m.c.hdr.type <= _IO_MAX) {
            MsgError(r, ENOSYS);
            continue;
        }
        if (m.c.hdr.type == GDN_MSG_PROBE) {
            uint64_t n = __atomic_load_n(&receives, __ATOMIC_ACQUIRE);
            MsgReply(r, EOK, &n, sizeof n);
            continue;
        }
        int e = 0;
        if (m.c.hdr.version != GDN_PROTO_VERSION)
            e = EBADMSG;
        else if (SENDER_CHECK && __atomic_load_n(&owner_pid, __ATOMIC_ACQUIRE) &&
                 i.pid != owner_pid)
            e = EACCES;
        else if (m.c.hdr.type == GDN_MSG_COMMAND && i.srcmsglen == sizeof m.c &&
                 m.c.hdr.size == sizeof m.c) {
            if (!isfinite(m.c.x0) || !isfinite(m.c.y0) || !isfinite(m.c.x1) || !isfinite(m.c.y1) ||
                !isfinite(m.c.v_max))
                e = EINVAL;
            else if (__atomic_exchange_n(&writer, 1, __ATOMIC_ACQUIRE))
                e = EBUSY;
            else {
                gdn_seq_write_begin(&cmd_rev);
                mailbox = m.c;
                gdn_seq_write_end(&cmd_rev);
                __atomic_store_n(&writer, 0, __ATOMIC_RELEASE);
            }
        } else if (m.c.hdr.type == GDN_MSG_MODE && i.srcmsglen == sizeof m.mode &&
                   m.mode.hdr.size == sizeof m.mode) {
            if (m.mode.mode < 1 || m.mode.mode > 3)
                e = EINVAL;
            else {
                __atomic_store_n(&mode, m.mode.mode, __ATOMIC_RELEASE);
                __atomic_store_n(&reason, m.mode.reason, __ATOMIC_RELEASE);
                __atomic_store_n(&hb, gdn_now(), __ATOMIC_RELEASE);
            }
        } else
            e = EBADMSG;
        if (!e) {
            int zero = 0;
            if (__atomic_compare_exchange_n(&owner_pid, &zero, i.pid, 0, __ATOMIC_RELEASE,
                                            __ATOMIC_RELAXED))
                owner_scoid = i.scoid;
            __atomic_fetch_add(&receives, 1, __ATOMIC_RELEASE);
        }
        gdn_event_t ev = {.seq = ++seq,
                          .t_ns = gdn_now(),
                          .kind = e ? 5 : 4,
                          .code = e,
                          .pid = getpid(),
                          .peer = i.pid,
                          .cmd_id = m.c.hdr.type,
                          .data = {m.c.x0, m.c.y0, m.c.x1, m.c.y1, m.c.v_max}};
        gdn_log_push(rxlogs[index], &ev, sizeof ev);
        if (e)
            MsgError(r, e);
        else
            MsgReply(r, EOK, NULL, 0);
    }
    return NULL;
}
int main(void) {
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    gdn_plant_shm_t *shm = gdn_shm(GDN_SHM_PLANT, sizeof *shm, 0);
    if (!shm)
        return 1;
    plant = name_open(GDN_NAME_PLANT, 0);
    if (plant < 0) {
        perror("controller plant connect");
        return 1;
    }
    loop_log = gdn_log_open("/gdn_log_ctl", 8192, sizeof(gdn_event_t), 1);
    rxlogs[0] = gdn_log_open("/gdn_log_ctl_rx0", 8192, sizeof(gdn_event_t), 1);
    rxlogs[1] = gdn_log_open("/gdn_log_ctl_rx1", 8192, sizeof(gdn_event_t), 1);
    if (!loop_log || !rxlogs[0] || !rxlogs[1] || gdn_priority(90))
        return 1;
    name_attach_t *a = name_attach(NULL, GDN_NAME_CTL, 0);
    if (!a) {
        perror("controller name_attach");
        return 1;
    }
    ch = a->chid;
    pthread_t threads[2];
    for (int i = 0; i < 2; i++) {
        int e = gdn_thread(&threads[i], receiver, (void *)(intptr_t)i, 90);
        if (e) {
            errno = e;
            perror("controller receiver");
            return 1;
        }
    }
    int timer = gdn_timer(100, 90);
    if (timer < 0)
        return 1;
    fprintf(stderr, "[gctl] ready pid=%d chid=%d rate=100\n", getpid(), ch);
    gdn_seg_t seg = {5, 1.75f, 120, 1.75f, 0, 1};
    uint32_t seen = 0, rev = 0;
    gdn_delay_t delay = {0};
    uint64_t seq = 0, expected = gdn_now() + 10000000ull;
    float px = 0, py = 0;
    uint64_t phantom_until = 0;
    uint32_t lead_id = 0;
    gdn_plant_shm_t s = {0}, perceived = {0};
    gdn_perc_t actors[GDN_MAX_ACTORS];
    while (running) {
        struct _pulse p;
        if (MsgReceivePulse(timer, &p, sizeof p, NULL) < 0)
            continue;
        uint64_t now = gdn_now(), late = now > expected ? now - expected : 0;
        expected += 10000000ull;
        if (late >= 10000000ull)
            expected += (late / 10000000ull) * 10000000ull;
        gdn_command_t c;
        uint32_t current = __atomic_load_n(&cmd_rev, __ATOMIC_ACQUIRE);
        if (current != rev && gdn_copy(&cmd_rev, &mailbox, &c, sizeof c)) {
            if (c.cmd_id > seen) {
                seg = (gdn_seg_t){c.x0, c.y0, c.x1, c.y1, c.v_max, c.stop_at_end};
                seen = c.cmd_id;
            }
            rev = current;
        }
        uint32_t m = __atomic_load_n(&mode, __ATOMIC_ACQUIRE),
                 why = __atomic_load_n(&reason, __ATOMIC_ACQUIRE);
        if (!gdn_snapshot(shm, &s) || now > s.t_truth_ns + 100000000ull ||
            !gdn_perception(&delay, &s, &perceived)) {
            m = 3;
            why = 4;
        }
        uint64_t last = __atomic_load_n(&hb, __ATOMIC_ACQUIRE);
        if (HB_CHECK && (!last || now > last + 200000000ull)) {
            m = 3;
            why = 2;
        }
        gdn_dyn_state_t ego = gdn_ego(&s);
        gdn_perc_set_t P = gdn_actors(&perceived, actors);
        /* Distinguish a missing lead from an actor that is still perceived and has
         * left the band. Only a missing id starts the one-second phantom. */
        float dx = seg.x1 - seg.x0, dy = seg.y1 - seg.y0, len = hypotf(dx, dy),
              ux = len > 0 ? dx / len : 1, uy = len > 0 ? dy / len : 0;
        float fx = ego.x + 3.5f * cosf(ego.psi), fy = ego.y + 3.5f * sinf(ego.psi), best = 1e9f;
        int lead = -1, present = 0;
        for (unsigned i = 0; i < P.n; i++) {
            if (perceived.actors[i].id == lead_id)
                present = 1;
            gdn_perc_t *v = &actors[i];
            float du = cosf(v->psi) * ux + sinf(v->psi) * uy,
                  dv = -cosf(v->psi) * uy + sinf(v->psi) * ux;
            float ex = v->type == 3 ? v->L : fabsf(du) * v->L / 2 + fabsf(dv) * v->W / 2,
                  ey = v->type == 3 ? v->L : fabsf(dv) * v->L / 2 + fabsf(du) * v->W / 2;
            float along = (v->x - fx) * ux + (v->y - fy) * uy,
                  across = -(v->x - fx) * uy + (v->y - fy) * ux;
            if (along + ex >= 0 && along - ex <= 60 && fabsf(across) <= 1.2f + ey &&
                along - ex < best) {
                best = along - ex;
                lead = (int)i;
            }
        }
        if (lead >= 0) {
            lead_id = perceived.actors[lead].id;
            px = fx + fmaxf(0, best) * ux;
            py = fy + fmaxf(0, best) * uy;
            phantom_until = 0;
        } else if (lead_id) {
            if (!present && !phantom_until)
                phantom_until = now + 1000000000ull;
            else if (present) {
                lead_id = 0;
                phantom_until = 0;
            }
        }
        if (phantom_until && now >= phantom_until) {
            phantom_until = 0;
            lead_id = 0;
        }
        float steer, accel;
        uint32_t flags;
        gdn_ctl_compute(&ego, &seg, m, &P, px, py,
                        phantom_until ? (uint32_t)(phantom_until / 1000000) : 0,
                        (uint32_t)(now / 1000000), 10, &steer, &accel, &flags);
        gdn_setpoint_t sp = {
            {GDN_MSG_SETPOINT, GDN_PROTO_VERSION, sizeof sp}, steer, accel, (uint32_t)seq};
        int e = gdn_send(plant, &sp, sizeof sp, NULL, 0);
        if (e < 0) {
            __atomic_store_n(&mode, 3, __ATOMIC_RELEASE);
            why = 5;
        }
        gdn_event_t ev = {
            .seq = ++seq,
            .t_ns = now,
            .kind = 1,
            .code = m,
            .pid = getpid(),
            .peer = owner_pid,
            .state_seq = s.state_seq,
            .cmd_id = seen,
            .t_snapshot_ns = perceived.t_truth_ns,
            .duration_ns = late,
            .data = {steer, accel, (float)why, (float)flags, seg.x0, seg.y0, seg.x1, seg.y1}};
        gdn_log_push(loop_log, &ev, sizeof ev);
    }
    return 0;
}
