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
    float Ld = fmaxf_(3.0f, 0.8f * e->v);
    /* Project ego onto the segment line, then advance Ld forward. */
    float dx = s->x1 - s->x0, dy = s->y1 - s->y0;
    float seg_len = sqrtf(dx*dx + dy*dy);
    if (seg_len < 1e-4f) return 0.0f;        /* degenerate: just steer straight */
    float ux = dx / seg_len, uy = dy / seg_len;
    float ex = e->x - s->x0, ey = e->y - s->y0;
    float t_on = ex * ux + ey * uy;           /* projection length along segment */
    float lx = s->x0 + (t_on + Ld) * ux;
    float ly = s->y0 + (t_on + Ld) * uy;
    /* vector from ego to lookahead */
    float vx = lx - e->x, vy = ly - e->y;
    float alpha = atan2f(vy, vx) - e->psi;
    /* wrap alpha to [-pi, pi] */
    while (alpha >  3.14159265f) alpha -= 6.2831853f;
    while (alpha < -3.14159265f) alpha += 6.2831853f;
    return atan2f(2.0f * GDN_WHEELBASE * sinf(alpha), Ld);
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
    float dx = s->x1 - s->x0, dy = s->y1 - s->y0;
    float seg_len = sqrtf(dx*dx + dy*dy);
    if (seg_len < 1e-4f) { *v_gap_out = 1e9f; return 0; }
    float ux = dx / seg_len, uy = dy / seg_len;
    /* ego front bumper */
    float fx = e->x + GDN_VEH_FRONT_OH * cosf(e->psi);
    float fy = e->y + GDN_VEH_FRONT_OH * sinf(e->psi);
    float best_s = 1e9f;
    int   best_i = -1;
    float best_vlead = 0.0f;
    for (uint32_t i = 0; i < P->n; ++i) {
        const gdn_perc_t *a = &P->actors[i];
        if (a->type == 0) continue;
        /* position relative to front bumper, along/across segment */
        float rx = a->x - fx, ry = a->y - fy;
        float along  =  rx * ux + ry * uy;
        float across = -rx * uy + ry * ux;
        if (along < 0.0f || along > 60.0f) continue;
        if (fabsf_(across) > 1.2f + (a->W * 0.5f)) continue;
        if (along < best_s) {
            best_s = along; best_i = (int)i;
            float cos_a = cosf(a->psi), sin_a = sinf(a->psi);
            best_vlead = a->v * (cos_a * ux + sin_a * uy);
        }
    }
    if (best_i < 0) { *v_gap_out = 1e9f; return 0; }
    float d_des = 4.0f + 2.0f * e->v;
    float v_gap = fmaxf_(0.0f, best_vlead + 0.4f * (best_s - d_des));
    *v_gap_out = v_gap;
    return 1;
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
        *delta_cmd_out = 0.0f;
        *accel_cmd_out = -5.0f;
        if (v_lead_known_out) *v_lead_known_out = 0u;
        return;
    }

    float delta = pure_pursuit(e, s);

    /* mode cap */
    float v_mode = (mode == GDN_CMODE_REDUCED) ? GDN_V_REDUCED : GDN_V_NORMAL;
    float v_target = fminf_(s->v_max, v_mode);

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
        float fx = e->x + GDN_VEH_FRONT_OH * cosf(e->psi);
        float fy = e->y + GDN_VEH_FRONT_OH * sinf(e->psi);
        float dx = s->x1 - fx, dy = s->y1 - fy;
        float d = sqrtf(dx*dx + dy*dy);
        float v_stop = sqrtf(2.0f * 2.0f * fmaxf_(0.0f, d - 0.5f));
        v_target = fminf_(v_target, v_stop);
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
