/* gctl control laws + gsup rollout engine. CLAUDE.md §8.2. */
#include "libgdn_ctl.h"

static inline float clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}
static inline float fabsf_(float x) { return x < 0 ? -x : x; }
static inline float fmaxf_(float a, float b) { return a > b ? a : b; }
static inline float fminf_(float a, float b) { return a < b ? a : b; }

/* Pure pursuit along a segment (x0,y0)->(x1,y1).
 * Lookahead Ld = max(3.0, 0.8·v).
 * delta = atan(2·L·sin(α)/Ld) where α is the angle to the lookahead point
 * from the vehicle's heading. */
static float pure_pursuit(const gdn_dyn_state_t *e, const gdn_seg_t *s) {
    if (e->psi == 0.0f && e->y == s->y0 && s->y0 == s->y1 && s->x1 > s->x0)
        return 0.0f;
    float Ld = fmaxf_(3.0f, 0.8f * e->v);
    /* Project ego onto the segment line, then advance Ld forward. */
    float dx = s->x1 - s->x0, dy = s->y1 - s->y0;
    float seg_len = sqrtf(dx*dx + dy*dy);
    if (seg_len < 1e-4f) return 0.0f;        /* degenerate: just steer straight */
    float ux = dx / seg_len, uy = dy / seg_len;
    float ex = e->x - s->x0, ey = e->y - s->y0;
    float cross_track = ex * uy - ey * ux;
    float vx = Ld * ux - cross_track * uy;
    float vy = Ld * uy + cross_track * ux;
    /* sin(alpha) is the lateral component of the normalized aim vector
     * in the vehicle frame. This avoids computing the intermediate angle. */
    float aim_length = sqrtf(Ld * Ld + cross_track * cross_track);
    float lateral = vy * cosf(e->psi) - vx * sinf(e->psi);
    return atan2f(2.0f * GDN_WHEELBASE * lateral, Ld * aim_length);
}

/* Gap-keeping (CLAUDE.md §8.2):
 *   lead = nearest perceived actor with any footprint point in the following
 *          band (segment ±1.2 m, 0–60 m ahead of front bumper)
 *   s = along-path gap from front bumper to the nearest lead point
 *   v_lead = lead speed along the path (projection)
 *   d_des = 4.0 + 2.0·v
 *   v_gap = max(0, v_lead + 0.4·(s − d_des))
 * We pick the actor that minimises along-path gap. For vehicles we use the
 * centre as the gap reference — a 1.2 m pessimistic bias is baked in via the
 * band half-width and d_des headway.
 */
static int find_gap_lead(const gdn_dyn_state_t *e, const gdn_seg_t *s,
                         const gdn_perc_set_t *P,
                         float *v_gap_out) {
    if (!P->n)
        return 0;
    float dx = s->x1 - s->x0, dy = s->y1 - s->y0;
    float seg_len = dy == 0.0f ? fabsf_(dx) : sqrtf(dx*dx + dy*dy);
    if (seg_len < 1e-4f) { *v_gap_out = 1e9f; return 0; }
    float ux = dx / seg_len, uy = dy / seg_len;
    /* ego front bumper */
    float fx = e->x + GDN_VEH_FRONT_OH * (e->psi == 0.0f ? 1.0f : cosf(e->psi));
    float fy = e->y + GDN_VEH_FRONT_OH * (e->psi == 0.0f ? 0.0f : sinf(e->psi));
    float best_s = 1e9f;
    int   best_i = -1;
    float best_vlead = 0.0f;
    for (uint32_t i = 0; i < P->n; ++i) {
        const gdn_perc_t *a = &P->actors[i];
        if (a->type == 0) continue;
        float rx = a->x - fx, ry = a->y - fy;
        float along = rx*ux + ry*uy, across = -rx*uy + ry*ux;
        float max_extent = a->type == 3 ? a->L : (a->L + a->W) * 0.5f;
        if (along + max_extent < -0.001f || along - max_extent > 60.001f ||
            fabsf_(across) > 1.201f + max_extent)
            continue;
        float cs = P->headings ? P->headings[i].x : cosf(a->psi);
        float sn = P->headings ? P->headings[i].y : sinf(a->psi);
        float du = cs*ux + sn*uy;
        float dv = -cs*uy + sn*ux;
        float extent_s, extent_y;
        if (a->type == 3) extent_s = extent_y = a->L;
        else {
            extent_s = fabsf_(du)*a->L*0.5f + fabsf_(dv)*a->W*0.5f;
            extent_y = fabsf_(dv)*a->L*0.5f + fabsf_(du)*a->W*0.5f;
        }
        if (along+extent_s < 0 || along-extent_s > 60) continue;
        if (fabsf_(across) > 1.2f+extent_y) continue;
        float gap = fmaxf_(0, along-extent_s);
        if (gap < best_s) {
            best_s=gap; best_i=(int)i; best_vlead=a->v*du;
        }
    }
    if (best_i < 0) { *v_gap_out = 1e9f; return 0; }
    float d_des = 4.0f + 2.0f * e->v;
    float v_gap = fmaxf_(0.0f, best_vlead + 0.4f * (best_s - d_des));
    *v_gap_out = v_gap;
    return 1;
}

/* Prepare for the supervisor's reduced mode before the front bumper reaches
 * its guard. The simulated speed loop needs distance to settle after braking.
 * This only lowers the cap; the supervisor still owns mode transitions. */
static float pedestrian_approach_cap(const gdn_dyn_state_t *ego, const gdn_perc_set_t *perception) {
    const float preparation_distance = 20.0f;
    const float settle_target = 2.50f;
    float front_x = ego->x + GDN_VEH_FRONT_OH * (ego->psi == 0.0f ? 1.0f : cosf(ego->psi));
    float front_y = ego->y + GDN_VEH_FRONT_OH * (ego->psi == 0.0f ? 0.0f : sinf(ego->psi));

    for (uint32_t i = 0; i < perception->n; ++i) {
        const gdn_perc_t *actor = &perception->actors[i];
        if (actor->type != 3)
            continue;
        float distance_to_crosswalk = GDN_CROSSWALK_X_MIN - front_x;
        if (gdn_ped_near_crosswalk(actor->x, actor->y) && ego->x <= GDN_CROSSWALK_X_MAX &&
            distance_to_crosswalk <= GDN_CROSSWALK_REDUCE_DISTANCE + preparation_distance)
            return settle_target;
        float dx = actor->x - front_x;
        float dy = actor->y - front_y;
        float reach = GDN_PEDESTRIAN_REDUCE_RADIUS + preparation_distance;
        if (dx >= 0.0f && dx * dx + dy * dy <= reach * reach)
            return settle_target;
    }
    return GDN_V_NORMAL;
}

void gdn_ctl_compute(const gdn_dyn_state_t *e,
                     const gdn_seg_t       *s,
                     uint32_t               mode,
                     const gdn_perc_set_t  *perc,
                     float phantom_x, float phantom_y, uint32_t phantom_until_ms,
                     uint32_t now_ms,
                     uint32_t dt_ms,
                     float *delta_cmd_out,
                     float *accel_cmd_out,
                     uint32_t *v_lead_known_out) {
    (void)dt_ms;
    uint32_t flags = 0;

    /* SAFE_STOP overrides everything. */
    if (mode == GDN_CMODE_SAFE_STOP) {
        gdn_seg_t lane = { .x0=e->x, .y0=GDN_EGO_Y_CENTRE,
            .x1=e->x+50.0f, .y1=GDN_EGO_Y_CENTRE };
        *delta_cmd_out = pure_pursuit(e, &lane);
        *accel_cmd_out = -5.0f;
        if (v_lead_known_out) *v_lead_known_out = 0u;
        return;
    }

    float delta = pure_pursuit(e, s);

    /* mode cap */
    float v_mode = (mode == GDN_CMODE_REDUCED) ? GDN_V_REDUCED : GDN_V_NORMAL;
    float v_target = fminf_(s->v_max, v_mode);
    v_target = fminf_(v_target, pedestrian_approach_cap(e, perc));

    /* gap */
    float v_gap = 1e9f;
    if (find_gap_lead(e, s, perc, &v_gap)) {
        v_target = fminf_(v_target, v_gap);
        flags |= 1u;   /* lead perceived */
    } else if (phantom_until_ms != 0u && now_ms < phantom_until_ms) {
        /* phantom lead: assume stationary at (phantom_x, phantom_y); forbid acceleration */
        /* compute along-path distance */
        float dx = s->x1 - s->x0, dy = s->y1 - s->y0;
        float seg_len = sqrtf(dx*dx + dy*dy);
        float ux = dx / seg_len, uy = dy / seg_len;
        float fx = e->x + GDN_VEH_FRONT_OH * cosf(e->psi);
        float fy = e->y + GDN_VEH_FRONT_OH * sinf(e->psi);
        float along = (phantom_x - fx) * ux + (phantom_y - fy) * uy;
        if (along > 0.0f) {
            float d_des = 4.0f + 2.0f * e->v;
            float v_phan = fmaxf_(0.0f, 0.4f * (along - d_des));
            v_target = fminf_(v_target, v_phan);
            flags |= 2u;   /* phantom */
        }
    }

    /* stop-at-end: brake so front bumper stops at (x1, y1) */
    if (s->stop_at_end) {
        float fx = e->x + GDN_VEH_FRONT_OH * (e->psi == 0.0f ? 1.0f : cosf(e->psi));
        float fy = e->y + GDN_VEH_FRONT_OH * (e->psi == 0.0f ? 0.0f : sinf(e->psi));
        float dx = s->x1 - s->x0, dy = s->y1 - s->y0;
        /* Signed distance along the path: once past the end it stays zero.
         * Euclidean distance grows again after an overshoot and accelerates
         * the shuttle away from its stop. */
        float d = 0;
        if (dy == 0.0f) {
            if (dx > 1e-4f)
                d = s->x1 - fx;
            else if (dx < -1e-4f)
                d = fx - s->x1;
        } else {
            float len = sqrtf(dx*dx + dy*dy);
            if (len > 1e-4f)
                d = ((s->x1-fx)*dx + (s->y1-fy)*dy)/len;
        }
        /* Account for the plant and proportional speed loop response before
         * applying the nominal 2 m/s² braking envelope. */
        const float decel = 2.0f;
        const float response = 0.85f;
        const float lag = decel * response;
        float stop_square = lag * lag + 2.0f * decel * fmaxf_(0.0f, d - 0.5f);
        float target_with_lag = v_target + lag;
        if (stop_square <= target_with_lag * target_with_lag)
            v_target = fminf_(v_target, sqrtf(stop_square) - lag);
        flags |= 4u;
    }

    /* standstill */
    float a_cmd;
    if (v_target < 0.3f && e->v < 0.1f) {
        a_cmd = -2.0f;
        flags |= 8u;
    } else {
        /* a_cmd = clamp(1.0·(v_target − v), −5.0, +2.0), no accel if phantom */
        a_cmd = clampf(1.0f * (v_target - e->v), -5.0f, (flags & 2u) ? 0.0f : +2.0f);
    }

    *delta_cmd_out = delta;
    *accel_cmd_out = a_cmd;
    if (v_lead_known_out) *v_lead_known_out = flags;
}
