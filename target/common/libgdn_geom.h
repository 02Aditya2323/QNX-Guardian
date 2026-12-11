/* libgdn_geom — exact geometric primitives shared by gsup rollout, gctl gap
 * law and the plant's own oracle-feed. Linked by gplant/gctl/gsup on target,
 * and by the host unit tests (same C, compiled with clang). No dynamic memory.
 *
 * CLAUDE.md §4.4, §8.3.
 */
#ifndef LIBGDN_GEOM_H
#define LIBGDN_GEOM_H

#include <stdint.h>
#include <math.h>

/* Scene constants (CLAUDE.md §4.2) — all metres. */
#define GDN_MAP_X_MIN         0.0f
#define GDN_MAP_X_MAX       140.0f
#define GDN_EGO_Y_MIN         0.0f
#define GDN_EGO_Y_MAX         3.5f     /* solid centre line */
#define GDN_EGO_Y_CENTRE      1.75f
#define GDN_ONCOMING_Y_MIN    3.5f
#define GDN_ONCOMING_Y_MAX    7.0f
#define GDN_SIDEWALK_S_YMAX   0.0f     /* y < 0 is south sidewalk */
#define GDN_SIDEWALK_N_YMIN   7.0f
#define GDN_BAY_X_MIN        66.0f
#define GDN_BAY_X_MAX        84.0f
#define GDN_BAY_Y_MIN        -3.0f
#define GDN_BAY_Y_MAX         0.0f
#define GDN_CROSSWALK_X_MIN  90.0f
#define GDN_CROSSWALK_X_MAX  94.0f

/* Vehicle (CLAUDE.md §4.1). Rear overhang 1.0 m behind the rear axle (the
 * reference point). Front 3.5 m ahead. Width 1.8 m. */
#define GDN_VEH_LEN           4.5f
#define GDN_VEH_WID           1.8f
#define GDN_VEH_REAR_OH       1.0f
#define GDN_VEH_FRONT_OH      3.5f
#define GDN_WHEELBASE         2.7f

/* Envelope parameters (CLAUDE.md §4.4). */
#define GDN_T_R               0.35f
#define GDN_A_B               5.0f
#define GDN_D_M               2.0f

/* Mode caps. */
#define GDN_V_NORMAL          8.33f
#define GDN_V_REDUCED         2.78f
#define GDN_CROSSWALK_REDUCE_DISTANCE 25.0f
#define GDN_PEDESTRIAN_REDUCE_RADIUS 12.0f

static inline int gdn_ped_near_crosswalk(float x, float y) {
    return x >= GDN_CROSSWALK_X_MIN - 2.0f && x <= GDN_CROSSWALK_X_MAX + 2.0f &&
           y >= -2.0f && y <= 9.0f;
}

typedef struct { float x, y; } gdn_vec2_t;

/* An oriented rectangle: centre, half-extents along local axes, heading. */
typedef struct {
    gdn_vec2_t c;         /* centre */
    float hx, hy;         /* half-extents (local x = forward, local y = left) */
    float psi;            /* heading, rad */
} gdn_obb_t;

/* Ego footprint as OBB. Reference point (x, y) is the REAR AXLE: the
 * geometric centre sits (FRONT_OH - WID_... wait, really: (LEN - 2*REAR_OH)/2
 * ahead of the reference, since rear overhang = REAR_OH behind the axle and
 * front overhang = FRONT_OH ahead of it, so centre = axle + (FRONT_OH -
 * REAR_OH)/2 along heading.
 *   centre offset along heading = (3.5 - 1.0)/2 = 1.25 m.
 */
static inline void gdn_ego_obb(float x, float y, float psi, gdn_obb_t *o) {
    const float offs = (GDN_VEH_FRONT_OH - GDN_VEH_REAR_OH) * 0.5f;  /* 1.25 */
    o->c.x = x + offs * (psi == 0.0f ? 1.0f : cosf(psi));
    o->c.y = y + offs * (psi == 0.0f ? 0.0f : sinf(psi));
    o->hx  = GDN_VEH_LEN * 0.5f;
    o->hy  = GDN_VEH_WID * 0.5f;
    o->psi = psi;
}

/* Generic rectangular actor OBB (sweeper, oncoming car). The ref point is the
 * body centre (CLAUDE.md §4.3: "centre starts x = 28.5"). */
static inline void gdn_actor_obb(float x, float y, float psi, float L, float W, gdn_obb_t *o) {
    o->c.x = x; o->c.y = y; o->hx = L * 0.5f; o->hy = W * 0.5f; o->psi = psi;
}

/* Fills 4 corners of an OBB (FL, FR, RR, RL in that order). */
void gdn_obb_corners(const gdn_obb_t *o, gdn_vec2_t out[4]);

/* Separating-axis test, 2D. Returns 1 if the two OBBs overlap (touching = 0). */
int gdn_obb_overlap(const gdn_obb_t *a, const gdn_obb_t *b);

/* OBB vs disk (pedestrian). Returns 1 if the disk overlaps the rectangle. */
int gdn_obb_disk_overlap(const gdn_obb_t *o, gdn_vec2_t c, float r);

/* Conservative continuous test for a disk moving in a straight line. */
int gdn_obb_disk_sweep(const gdn_obb_t *o, gdn_vec2_t start, gdn_vec2_t end, float radius);

/* Signed distance from the OBB *outward* to a disk centre. Positive = disk is
 * outside; negative = inside (no meaningful magnitude in that case). */
float gdn_obb_disk_dist(const gdn_obb_t *o, gdn_vec2_t c);

/* Required stopping distance at speed v (m/s). */
static inline float gdn_d_req(float v) {
    return v * GDN_T_R + (v * v) / (2.0f * GDN_A_B) + GDN_D_M;
}

/* Build the braking corridor as an OBB sitting ahead of the front bumper.
 * Length = d_req(v); width = ego width + extra. */
static inline void gdn_braking_corridor(float x, float y, float psi, float v,
                                        float extra, gdn_obb_t *o) {
    float d = gdn_d_req(v);
    float cs = psi == 0.0f ? 1.0f : cosf(psi);
    float sn = psi == 0.0f ? 0.0f : sinf(psi);
    float front_x = x + GDN_VEH_FRONT_OH * cs;
    float front_y = y + GDN_VEH_FRONT_OH * sn;
    o->c.x = front_x + (d * 0.5f) * cs;
    o->c.y = front_y + (d * 0.5f) * sn;
    o->hx  = d * 0.5f;
    o->hy  = (GDN_VEH_WID + extra) * 0.5f;
    o->psi = psi;
}

/* All four corners of the ego footprint must be strictly inside the ego lane
 * and >= margin from the centre line / sidewalks. Returns 1 = inside, 0 = not.
 * Does NOT check the loading bay (bay is drivable only for the sweeper). */
int gdn_ego_in_lane(float x, float y, float psi, float margin);

/* Is the point in the oncoming lane, including margin? Used for proposal V9. */
int gdn_point_in_oncoming(float x, float y);

/* Is the point on a sidewalk? */
int gdn_point_on_sidewalk(float x, float y);

#endif
