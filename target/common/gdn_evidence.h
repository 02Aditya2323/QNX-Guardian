#ifndef GDN_EVIDENCE_H
#define GDN_EVIDENCE_H
#include "gdn_runtime.h"
#define GDN_WIRE_MAGIC 0x474e4454u
#define GDN_WIRE_VERSION 3u
/* Packed little-endian aarch64 records; host verifies version and exact size.
 */
typedef struct __attribute__((packed)) {
    uint32_t magic, version;
    uint64_t t_ns, tick;
    uint32_t state_seq, mode, reason, flags;
    float ex, ey, epsi, ev, edelta, ea, last_steer, last_accel;
    uint32_t n_actors;
    struct __attribute__((packed)) {
        uint32_t id, type;
        float x, y, psi, v, L, W;
    } actors[GDN_MAX_ACTORS];
    uint64_t overruns, release_late_ns, recv_count;
    uint32_t sender_pid;
    uint32_t signal_state;
    float signal_stop_x;
    uint32_t contact;
    uint64_t contact_tick;
    uint32_t actor_flags[GDN_MAX_ACTORS];
} gdn_wire_t;
typedef struct __attribute__((packed)) {
    uint64_t seq, t_ns;
    uint32_t kind, code, pid, peer, state_seq, cmd_id;
    uint64_t t_snapshot_ns, duration_ns;
    float data[8];
} gdn_event_t;
/* Each ring has exactly ONE writer. The observer maps it read-only and
 * retains its cursor privately, so recording cannot modify TCB buffers.
 * Slots have generation stamps before/after the payload. No reader spins. */
typedef struct {
    uint64_t head;
    uint32_t cap, size;
    uint8_t data[];
} gdn_log_t;
static inline gdn_log_t *gdn_log_open(const char *name, uint32_t cap, uint32_t size, int create) {
    size = (size + 7u) & ~7u;
    size_t bytes = sizeof(gdn_log_t) + (size_t)cap * (size + 16);
    gdn_log_t *r = gdn_shm(name, bytes, create);
    if (r && create) {
        memset(r, 0, bytes);
        r->cap = cap;
        r->size = size;
    }
    return r;
}
static inline void gdn_log_push(gdn_log_t *r, const void *p, size_t n) {
    uint64_t h = __atomic_load_n(&r->head, __ATOMIC_RELAXED), v = (h + 1) * 2;
    uint8_t *slot = r->data + (h & (r->cap - 1)) * (r->size + 16);
    __atomic_store_n((uint64_t *)slot, v | 1, __ATOMIC_SEQ_CST);
    memcpy(slot + 8, p, n);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n((uint64_t *)(slot + 8 + r->size), v, __ATOMIC_RELEASE);
    __atomic_store_n((uint64_t *)slot, v, __ATOMIC_RELEASE);
    __atomic_store_n(&r->head, h + 1, __ATOMIC_RELEASE);
}
static inline int gdn_log_read(const gdn_log_t *r, uint64_t cursor, void *p, size_t n) {
    uint64_t h = __atomic_load_n(&r->head, __ATOMIC_ACQUIRE);
    if (cursor >= h)
        return 0;
    if (h - cursor > r->cap)
        return -1;
    const uint8_t *slot = r->data + (cursor & (r->cap - 1)) * (r->size + 16);
    uint64_t v = (cursor + 1) * 2;
    if (__atomic_load_n((uint64_t *)slot, __ATOMIC_ACQUIRE) != v)
        return -1;
    memcpy(p, slot + 8, n);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return __atomic_load_n((uint64_t *)slot, __ATOMIC_ACQUIRE) == v &&
                   __atomic_load_n((uint64_t *)(slot + 8 + r->size), __ATOMIC_ACQUIRE) == v
               ? 1
               : -1;
}
static inline void gdn_wire(const gdn_plant_shm_t *s, gdn_wire_t *w) {
    memset(w, 0, sizeof *w);
    w->magic = GDN_WIRE_MAGIC;
    w->version = GDN_WIRE_VERSION;
    w->tick = s->tick;
    w->t_ns = s->t_truth_ns;
    w->state_seq = s->state_seq;
    w->ex = s->ego.x;
    w->ey = s->ego.y;
    w->epsi = s->ego.psi;
    w->ev = s->ego.v;
    w->edelta = s->ego.delta;
    w->ea = s->ego.a;
    w->last_steer = s->last_setpoint.steer_rad;
    w->last_accel = s->last_setpoint.accel_mps2;
    w->signal_state=s->signal_state; w->signal_stop_x=s->signal_stop_x;
    w->contact=s->contact; w->contact_tick=s->contact_tick;
    w->n_actors = s->n_actors;
    for (uint32_t i = 0; i < s->n_actors; i++) {
        w->actor_flags[i]=s->actors[i].flags;
        w->actors[i].id = s->actors[i].id;
        w->actors[i].type = s->actors[i].type;
        w->actors[i].x = s->actors[i].x;
        w->actors[i].y = s->actors[i].y;
        w->actors[i].psi = s->actors[i].psi;
        w->actors[i].v = s->actors[i].v;
        w->actors[i].L = s->actors[i].shape_l;
        w->actors[i].W = s->actors[i].shape_w;
    }
}
#endif
