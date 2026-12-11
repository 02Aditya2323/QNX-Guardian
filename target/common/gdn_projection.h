#ifndef GDN_PROJECTION_H
#define GDN_PROJECTION_H
#include "gdn_state.h"
#include "libgdn_ctl.h"
static inline gdn_dyn_state_t gdn_ego(const gdn_plant_shm_t *s) {
    return (gdn_dyn_state_t){s->ego.x, s->ego.y, s->ego.psi, s->ego.v, s->ego.delta, s->ego.a};
}
static inline gdn_perc_set_t gdn_actors(const gdn_plant_shm_t *s, gdn_perc_t *a) {
    for (uint32_t i = 0; i < s->n_actors; i++)
        a[i] = (gdn_perc_t){s->actors[i].type,   s->actors[i].x, s->actors[i].y,
                            s->actors[i].psi,    s->actors[i].v, s->actors[i].shape_l,
                            s->actors[i].shape_w};
    return (gdn_perc_set_t){.actors = a, .n = s->n_actors};
}
#endif
