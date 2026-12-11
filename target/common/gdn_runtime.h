/* Bounded, allocation-free runtime helpers after startup. QNX 8.0 only. */
#ifndef GDN_RUNTIME_H
#define GDN_RUNTIME_H
#include "gdn_state.h"
#include "libgdn/seqlock.h"
#include "libgdn_ctl.h"
#include "libgdn_dyn.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
static inline uint64_t gdn_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}
static inline int gdn_priority(int priority) {
    struct sched_param s = {.sched_priority = priority};
    int e = pthread_setschedparam(pthread_self(), SCHED_RR, &s);
    if (e) {
        errno = e;
        perror("thread priority");
    }
    return e;
}
static inline int gdn_thread(pthread_t *thread, void *(*fn)(void *), void *arg, int priority) {
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, SCHED_RR);
    struct sched_param sp = {.sched_priority = priority};
    pthread_attr_setschedparam(&attr, &sp);
    int e = pthread_create(thread, &attr, fn, arg);
    pthread_attr_destroy(&attr);
    if (e) {
        errno = e;
        perror("pthread_create");
    }
    return e;
}
static inline int gdn_timer(int hz, int priority) {
    int ch = ChannelCreate(_NTO_CHF_PRIVATE), co;
    if (ch < 0 || (co = ConnectAttach(0, 0, ch, _NTO_SIDE_CHANNEL, 0)) < 0)
        return -1;
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, co, priority, GDN_PULSE_TICK, 0);
    timer_t t;
    if (timer_create(CLOCK_MONOTONIC, &ev, &t) < 0)
        return -1;
    struct itimerspec its = {{0, 1000000000L / hz}, {0, 1000000000L / hz}};
    if (timer_settime(t, 0, &its, NULL) < 0)
        return -1;
    return ch;
}
static inline int gdn_send(int co, const void *p, size_t n, void *reply, size_t rn) {
    uint64_t ns = 50000000ull;
    if (TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, NULL, &ns, NULL) < 0)
        return -1;
    return MsgSend(co, p, n, reply, rn);
}
static inline void *gdn_shm(const char *name, size_t size, int create) {
    int fd = shm_open(name, create ? (O_RDWR | O_CREAT | O_TRUNC) : O_RDONLY, 0640);
    if (fd < 0) {
        perror(name);
        return NULL;
    }
    if (create && (ftruncate(fd, size) < 0 || fchmod(fd, 0640) < 0)) {
        close(fd);
        return NULL;
    }
    if (create && geteuid() == 0)
        (void)fchown(fd, -1, 750);
    void *p = mmap(NULL, size, create ? (PROT_READ | PROT_WRITE) : PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) {
        perror("mmap");
        return NULL;
    }
    return p;
}
static inline int gdn_snapshot(const gdn_plant_shm_t *src, gdn_plant_shm_t *dst) {
    for (int n = 0; n < 4; n++) {
        uint32_t s = __atomic_load_n(&src->state_seq, __ATOMIC_ACQUIRE);
        if (s & 1)
            continue;
        memcpy(dst, src, sizeof *dst);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (s == __atomic_load_n(&src->state_seq, __ATOMIC_ACQUIRE))
            return dst->magic == GDN_STATE_MAGIC && dst->version == GDN_STATE_VERSION &&
                   dst->n_actors <= GDN_MAX_ACTORS;
    }
    return 0;
}
/* Never spin on a preempted lower-priority writer. Readers keep their last
 * complete value, or fail safe if no complete/fresh value exists. */
static inline int gdn_copy(const volatile uint32_t *rev, const void *src, void *dst, size_t n) {
    for (int i = 0; i < 3; i++) {
        uint32_t s = __atomic_load_n(rev, __ATOMIC_ACQUIRE);
        if (s & 1)
            continue;
        memcpy(dst, src, n);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (s == __atomic_load_n(rev, __ATOMIC_ACQUIRE))
            return 1;
    }
    return 0;
}
typedef struct {
    gdn_plant_shm_t slots[32];
    unsigned head, count;
} gdn_delay_t;
static inline int gdn_perception(gdn_delay_t *d, const gdn_plant_shm_t *s, gdn_plant_shm_t *out) {
    if (!d->count || d->slots[(d->head - 1) & 31].tick != s->tick) {
        d->slots[d->head++ & 31] = *s;
        if (d->count < 32)
            d->count++;
    }
    for (unsigned i = 0; i < d->count; i++) {
        const gdn_plant_shm_t *a = &d->slots[(d->head - 1 - i) & 31];
        if (s->t_truth_ns >= a->t_truth_ns + 50000000ull) {
            *out = *a;
            out->ego = s->ego;
            out->last_setpoint = s->last_setpoint;
            return 1;
        }
    }
    return 0;
}
#include "gdn_projection.h"
#endif
