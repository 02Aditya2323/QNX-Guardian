/* libgdn_ctl — the controller kernel: pure-pursuit + speed law + gap law +
 * stop-at-end + standstill. Linked by gctl (as its loop body) AND by gsup's
 * V10/V11 rollout. If the two ever diverged, V10/V11 would predict something
 * gctl doesn't do. Same source, same binary.
 *
 * CLAUDE.md §8.2.
 */
#ifndef LIBGDN_CTL_H
#define LIBGDN_CTL_H

#include <stdint.h>
#include "libgdn_geom.h"
#include "libgdn_dyn.h"

typedef struct {
    float x0, y0, x1, y1;   /* commanded path segment */
    float v_max;            /* speed limit along segment (gsup already clamped to mode cap) */
    uint32_t stop_at_end;   /* stop with the front bumper at (x1,y1) */
} gdn_seg_t;

/* A simplified perceived actor from the ego's perspective (ground truth with
 * the 50 ms delay already applied). Only the fields the control laws need. */
typedef struct {
    uint32_t type;      /* GDN_ACTOR_* ; 0 = empty */
    float    x, y;      /* centre */
    float    psi;
    float    v;         /* speed along its own heading */
    float    L, W;      /* shape (pedestrian: L=radius, W=0) */
} gdn_perc_t;

typedef struct {
    const gdn_perc_t *actors;
    uint32_t n;
    const gdn_vec2_t *headings; /* optional unit vectors, one per actor */
} gdn_perc_set_t;

/* Mode as the controller sees it. */
#define GDN_CMODE_NORMAL    1u
#define GDN_CMODE_REDUCED   2u
#define GDN_CMODE_SAFE_STOP 3u

/* Compute steering (rad) + accel (m/s²) for one tick.
 * ego state: current (x,y,psi,v,delta,a). last-gap info is NOT persisted
 * across calls here — gctl owns that (phantom-lead memory). That avoids any
 * cross-call hidden state when gsup calls this from its rollout.
 *
 * phantom_x/y/until_ms describe a stationary phantom lead that is still in
 * effect (gctl updates these across its own loop ticks). If until_ms == 0,
 * no phantom. gsup's rollout passes 0 (it considers fresh perception only).
 *
 * dt_ms is the control period (10 ms on target; the rollout re-steps every 10 ms).
 */
void gdn_ctl_compute(const gdn_dyn_state_t *ego,
                     const gdn_seg_t       *seg,
                     uint32_t               mode,
                     const gdn_perc_set_t  *perc,
                     float phantom_x, float phantom_y, uint32_t phantom_until_ms,
                     uint32_t now_ms,
                     uint32_t dt_ms,
                     float *delta_cmd_out,
                     float *accel_cmd_out,
                     uint32_t *v_lead_known_out  /* bitfield of indicators for logging */);

#endif
