#include "gdn_rollout.h"
#include <stdio.h>
#include <stdlib.h>
int main(void) {
    gdn_perc_set_t P = {0};
    unsigned accepted = 0, rejected = 0;
    for (int speed = 0; speed <= 8; speed += 2)
        for (int offset = -2; offset <= 2; offset++)
            for (int yaw = -1; yaw <= 1; yaw++) {
                gdn_dyn_state_t e = {
                    .x = 10, .y = 1.75f + offset * .05f, .psi = yaw * .01f, .v = speed};
                gdn_seg_t old = {10, 1.75f, 55, 1.75f, 8.3f, 1},
                          next = {10, 1.75f, 55, 1.75f, 8.3f, 1};
                unsigned rule = 0;
                if (gdn_rollout(&e, 0, 0, &old, &next, 1, &P, &rule))
                    accepted++;
                else
                    rejected++;
            }
    if (!accepted) {
        fprintf(stderr, "no safe rollout accepted\n");
        return 1;
    }
    gdn_dyn_state_t e = {.x = 10, .y = 1.75f, .v = 1};
    gdn_seg_t old = {10, 1.75f, 60, 1.75f, 1, 1}, bad = {10, 1.75f, 60, 5.25f, 1, 1};
    unsigned rule = 0;
    if (gdn_rollout(&e, 0, 0, &old, &bad, 1, &P, &rule) || rule != 10) {
        fprintf(stderr, "slow lane breach outside old 4s horizon accepted\n");
        return 1;
    }
    gdn_perc_t crossing = {
        .type = 3, .x = 15.5f, .y = -1.0f, .psi = 1.57079633f, .v = 2.0f, .L = 0.3f};
    const gdn_perc_set_t nearby = {.actors = &crossing, .n = 1};
    if (gdn_rollout(&e, 0, 0, &old, &old, 1, &nearby, &rule) || rule != 11) {
        fprintf(stderr, "predicted crossing conflict on repeated route accepted (rule %u)\n", rule);
        return 1;
    }
    printf("rollout grid: accepted=%u rejected=%u; late-horizon breach rejected\n", accepted,
           rejected);
    return 0;
}
