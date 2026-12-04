/* Single-producer, single-consumer lock-free ring of fixed-size records.
 * Used for the plant ring, ctl ring, sup-decisions ring and denials ring.
 * Writer increments head after writing; reader reads tail..head-1. Overflow
 * advances tail — we drop old on purpose (CLAUDE.md §7.4: "Rings never block").
 * Consumers detect drops via seq gaps (I2).
 */
#ifndef GDN_RING_H
#define GDN_RING_H

#include <stdint.h>

/* The slot header; concrete rings embed this + their payload. */
typedef struct {
    uint64_t seq;        /* monotonic from 1; 0 == empty */
    uint64_t t_ns;       /* producer timestamp (ClockCycles -> ns) */
} gdn_ring_hdr_t;

typedef struct {
    uint32_t cap;        /* power of two */
    uint32_t rec_size;   /* bytes per record (incl. header) */
    volatile uint64_t head;   /* producer-only writes */
    volatile uint64_t tail;   /* consumer updates; producer reads to compute drops */
    volatile uint64_t drops;  /* producer increments on overwrite */
    uint8_t  data[];     /* cap * rec_size bytes follow */
} gdn_ring_t;

/* Producer: never blocks. Overwrites the oldest slot if full and bumps drops. */
static inline void gdn_ring_push(gdn_ring_t *r, const void *rec) {
    uint64_t h = r->head;
    uint64_t t = r->tail;
    if (h - t >= r->cap) {
        __atomic_store_n(&r->tail, t + 1u, __ATOMIC_RELEASE);  /* drop oldest */
        __atomic_fetch_add(&r->drops, 1u, __ATOMIC_RELAXED);
    }
    void *slot = r->data + (h & (r->cap - 1u)) * r->rec_size;
    __builtin_memcpy(slot, rec, r->rec_size);
    __atomic_store_n(&r->head, h + 1u, __ATOMIC_RELEASE);
}

/* Consumer: returns 1 if a record was copied, 0 if empty. */
static inline int gdn_ring_pop(gdn_ring_t *r, void *out) {
    uint64_t t = __atomic_load_n(&r->tail, __ATOMIC_ACQUIRE);
    uint64_t h = __atomic_load_n(&r->head, __ATOMIC_ACQUIRE);
    if (t == h) return 0;
    void *slot = r->data + (t & (r->cap - 1u)) * r->rec_size;
    __builtin_memcpy(out, slot, r->rec_size);
    __atomic_store_n(&r->tail, t + 1u, __ATOMIC_RELEASE);
    return 1;
}

#endif
