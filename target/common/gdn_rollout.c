#include "gdn_rollout.h"
#include <stddef.h>
int gdn_rollout(const gdn_dyn_state_t *start, float held_d, float held_a, const gdn_seg_t *old,
                const gdn_seg_t *next, uint32_t mode, const gdn_perc_set_t *P, uint32_t *rule) {
    const int switches[] = {10, 19};
    gdn_perc_t moving[8];
    gdn_vec2_t headings[8];
    float vx[8], vy[8];
    if (P->n > sizeof moving / sizeof *moving) {
        *rule = 11;
        return 0;
    }
    for (unsigned i = 0; i < P->n; i++) {
        const gdn_perc_t *actor = &P->actors[i];
        moving[i] = *actor;
        headings[i] = (gdn_vec2_t){cosf(actor->psi), sinf(actor->psi)};
        vx[i] = actor->v * headings[i].x;
        vy[i] = actor->v * headings[i].y;
    }
    /* The switch cannot change the setpoints when both commands use the same
     * straight line, gap axis, speed cap and stopping point. */
    int same_straight_command =
        held_d == 0.0f && start->delta == 0.0f && start->psi == 0.0f &&
        start->y == old->y0 && old->y0 == old->y1 && old->y1 == next->y0 &&
        next->y0 == next->y1 && old->x1 == next->x1 &&
        old->x1 - old->x0 > 1e-4f && next->x1 - next->x0 > 1e-4f &&
        old->v_max == next->v_max && old->stop_at_end == next->stop_at_end;
    int branches = same_straight_command ? 1 : 2;
    const gdn_perc_set_t perceived = {.actors = moving, .n = P->n, .headings = headings};
    for (int branch = 0; branch < branches; branch++) {
        gdn_dyn_state_t e = *start;
        float d = held_d, a = held_a;
        int finished = 0;
        for (int k = 0; k < 12000; k++) {
            float time = k * 0.01f;
            for (unsigned i = 0; i < P->n; i++) {
                moving[i].x = P->actors[i].x + vx[i] * time;
                moving[i].y = P->actors[i].y + vy[i] * time;
            }
            if (k)
                gdn_ctl_compute(&e, k < switches[branch] ? old : next, mode, &perceived, 0, 0, 0,
                                k * 10, 10, &d, &a, NULL);
            gdn_dyn_step(&e, d, a, 0.01f);
            if (!gdn_ego_in_lane(e.x, e.y, e.psi, 0.25f)) {
                *rule = 10;
                return 0;
            }
            if (time < 3) {
                gdn_obb_t ego, corr;
                gdn_ego_obb(e.x, e.y, e.psi, &ego);
                gdn_braking_corridor(e.x, e.y, e.psi, e.v, 0.6f, &corr);
                ego.hx += 0.25f;
                ego.hy += 0.25f;
                for (unsigned i = 0; i < P->n; i++) {
                    gdn_perc_t *v = &moving[i];
                    if (!v->type)
                        continue;
                    int hit;
                    if (v->type == 3) {
                        gdn_vec2_t p = {v->x, v->y};
                        hit = gdn_obb_disk_overlap(&ego, p, v->L) ||
                              gdn_obb_disk_overlap(&corr, p, v->L + 0.25f);
                    } else {
                        gdn_obb_t box;
                        gdn_actor_obb(v->x, v->y, v->psi, v->L, v->W, &box);
                        box.hx += 0.25f;
                        box.hy += 0.25f;
                        hit = gdn_obb_overlap(&ego, &box) || gdn_obb_overlap(&corr, &box);
                    }
                    if (hit) {
                        *rule = 11;
                        return 0;
                    }
                }
            }
            int last_switch = same_straight_command ? switches[1] : switches[branch];
            if (k > last_switch + 5 && e.v < 0.05f && a < 0) {
                finished = 1;
                break;
            }
        }
        if (!finished) {
            *rule = 10;
            return 0;
        }
    }
    *rule = 0;
    return 1;
}
