#define _POSIX_C_SOURCE 200809L
/* Measure the production rollout in isolation. No runtime services are modified. */
#include "gdn_rollout.h"
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

static uint64_t now_ns(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000u + now.tv_nsec;
}

static int run_trials(const char *name, const gdn_dyn_state_t *ego, const gdn_seg_t *old,
                      const gdn_seg_t *route, const gdn_perc_set_t *perception) {
    for (int i = 0; i < 51; ++i) {
        uint32_t rule = 0;
        uint64_t start = now_ns();
        int accepted = gdn_rollout(ego, 0, 0, old, route, GDN_CMODE_NORMAL, perception, &rule);
        uint64_t elapsed = now_ns() - start;
        if (i)
            printf("%s,%d,%" PRIu64 ",%d,%u\n", name, i, elapsed, accepted, rule);
        if (!accepted)
            return 1;
    }
    return 0;
}

int main(void) {
    const gdn_dyn_state_t ego = {.x = 5, .y = 1.75f};
    const gdn_seg_t hold = {5, 1.75f, 5, 1.75f, 0, 1};
    const gdn_seg_t route = {5, 1.75f, 120, 1.75f, 8.3f, 1};
    const gdn_seg_t gently_angled = {5, 1.75f, 120, 1.95f, 8.3f, 1};
    const gdn_seg_t slow = {5, 1.75f, 120, 1.75f, 1.05f, 1};
    const gdn_perc_t actors[] = {
        {.type = 2, .x = 28.5f, .y = 1.75f, .v = 2.5f, .L = 7, .W = 2.4f},
        {.type = 1, .x = 135, .y = 5.25f, .psi = 3.14159265f, .v = 8, .L = 4.5f, .W = 1.8f},
        {.type = 3, .x = 92, .y = -1, .L = .3f},
    };
    const gdn_perc_set_t perception = {.actors = actors, .n = sizeof actors / sizeof *actors};
    const gdn_perc_set_t empty = {0};
    puts("case,trial,ns,accepted,rule");
    return (run_trials("act1_initial", &ego, &hold, &route, &perception) ||
            run_trials("act1_repeat", &ego, &route, &route, &perception) ||
            run_trials("angled", &ego, &hold, &gently_angled, &empty) ||
            run_trials("slow", &ego, &hold, &slow, &empty));
}
