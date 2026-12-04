/* libgdn_dyn — the bicycle plant used by gplant AND by gsup's closed-loop
 * rollout (so they can never disagree by a hidden factor). Pure function:
 * take state + commands + dt and return advanced state.
 *
 * CLAUDE.md §4.1. Semi-implicit Euler.
 */
#ifndef LIBGDN_DYN_H
#define LIBGDN_DYN_H

#include "libgdn_geom.h"       /* GDN_WHEELBASE */

#define GDN_DELTA_MAX    0.50f
#define GDN_DELTA_RATE   0.60f    /* rad/s */
#define GDN_TAU_DELTA    0.10f
#define GDN_TAU_A        0.20f
#define GDN_A_MIN       -6.0f
#define GDN_A_MAX       +2.5f

typedef struct {
    float x, y, psi;
    float v;
    float delta;    /* actual steering (lagged) */
    float a;        /* actual accel (lagged) */
} gdn_dyn_state_t;

/* Advance one step. delta_cmd/accel_cmd are the *latest* commands from gctl;
 * the function clamps internally. dt in seconds (e.g. 1/200). */
void gdn_dyn_step(gdn_dyn_state_t *s, float delta_cmd, float accel_cmd, float dt);

#endif
