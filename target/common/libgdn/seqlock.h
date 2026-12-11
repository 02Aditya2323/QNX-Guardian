/* Minimal single-writer, multi-reader seqlock for gdn_plant_shm_t.
 * Not a general seqlock: no memory barriers beyond the compiler fences; we rely
 * on QNX aarch64 and the fact that CLAUDE.md §9.6 pins -smp 1 (no inter-core
 * reordering to reason about). If SMP is ever enabled this file must grow a
 * DMB.
 */
#ifndef GDN_SEQLOCK_H
#define GDN_SEQLOCK_H

#include <stdint.h>

static inline void gdn_seq_write_begin(volatile uint32_t *s) {
  uint32_t v = *s;
  __atomic_store_n(s, v + 1u, __ATOMIC_SEQ_CST); /* odd => writer in progress */
}
static inline void gdn_seq_write_end(volatile uint32_t *s) {
  uint32_t v = *s;
  __atomic_store_n(s, v + 1u, __ATOMIC_RELEASE); /* even => stable */
}
static inline uint32_t gdn_seq_read_begin(const volatile uint32_t *s) {
  return __atomic_load_n(s, __ATOMIC_ACQUIRE);
}
static inline int gdn_seq_read_retry(const volatile uint32_t *s,
                                     uint32_t start) {
  __atomic_thread_fence(__ATOMIC_ACQUIRE);
  return (start & 1u) || __atomic_load_n(s, __ATOMIC_ACQUIRE) != start;
}

#endif
