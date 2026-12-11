/* Shared-memory ground truth layout. Written only by gplant.
 * Readers (gctl current odometry, gsup perception delay buffer, gobs telemetry)
 * use the seqlock: read state_seq, read fields, re-read state_seq, retry on odd
 * or changed. No AI process can open /gdn_plant — mode 0640 group 750.
 */
#ifndef GDN_STATE_H
#define GDN_STATE_H

#include <stdint.h>
#include "gdn_msg.h"

#define GDN_MAX_ACTORS 8

#define GDN_ACTOR_BUS 4u
#define GDN_ACTOR_NONE        0u
#define GDN_ACTOR_CAR         1u
#define GDN_ACTOR_TRUCK       2u    /* sweeper */
#define GDN_ACTOR_PEDESTRIAN  3u

typedef struct {
    uint32_t id;                    /* 0 = empty slot */
    uint32_t type;                  /* GDN_ACTOR_* */
    float    x, y, psi;             /* centre pose, metres/rad, map frame */
    float    v;                     /* speed along heading, m/s */
    float    shape_l, shape_w;      /* vehicle: full length/width; pedestrian: shape_l = radius, shape_w = 0 */
    uint64_t t_truth_ns;            /* monotonic ns when gplant wrote this */
    uint32_t flags;
} gdn_actor_t;

typedef struct {
    float x, y, psi, v, delta, a;
} gdn_ego_t;

typedef struct {
    float steer_rad;
    float accel_mps2;
} gdn_setpt_t;

/* The layout MUST be stable across the 5 processes. Any change bumps the magic. */
#define GDN_STATE_MAGIC   0x47444E53u  /* 'GDNS' */
#define GDN_STATE_VERSION 2u

typedef struct {
    uint32_t magic;                 /* GDN_STATE_MAGIC */
    uint32_t version;               /* GDN_STATE_VERSION */

    /* Seqlock: writer increments to odd before write, to even after.
     * Readers retry on odd/changed. Only gplant writes. */
    volatile uint32_t state_seq;
    uint32_t _pad0;

    uint64_t tick;                  /* plant tick counter */
    uint64_t t_truth_ns;            /* monotonic ns of this snapshot */

    gdn_ego_t   ego;
    gdn_setpt_t last_setpoint;      /* explicitly read by V10/V11 rollout */

    uint32_t  n_actors;
    uint32_t  _pad1;
    gdn_actor_t actors[GDN_MAX_ACTORS];
    uint32_t signal_state, contact, active_contact;
    float signal_stop_x;
    uint64_t contact_tick;
} gdn_plant_shm_t;

#endif /* GDN_STATE_H */
