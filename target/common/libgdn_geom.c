/* libgdn_geom implementation. Plain C, no heap, no QNX APIs.
 * Builds on QNX (qcc) and on the host (clang/gcc) with the same source.
 * CLAUDE.md §4, §8.3; see also host unit tests under tests/host/.
 */
#include "libgdn_geom.h"

static inline float fminf_(float a, float b) { return a < b ? a : b; }
static inline float fmaxf_(float a, float b) { return a > b ? a : b; }

void gdn_obb_corners(const gdn_obb_t *o, gdn_vec2_t out[4]) {
    float c = cosf(o->psi), s = sinf(o->psi);
    float hx = o->hx, hy = o->hy;
    /* local corners: (+hx,+hy)=FL (front-left), (+hx,-hy)=FR, (-hx,-hy)=RR, (-hx,+hy)=RL */
    const float lx[4] = {  hx,  hx, -hx, -hx };
    const float ly[4] = {  hy, -hy, -hy,  hy };
    for (int i = 0; i < 4; ++i) {
        out[i].x = o->c.x + lx[i] * c - ly[i] * s;
        out[i].y = o->c.y + lx[i] * s + ly[i] * c;
    }
}

/* 2D SAT for OBBs. Project both onto each of a's and b's local axes; if any
 * axis has disjoint projections, the OBBs are separate. "Touching" (= 0 gap)
 * reports 0 — a strict-overlap test, consistent with d_req being conservative.
 */
int gdn_obb_overlap(const gdn_obb_t *a, const gdn_obb_t *b) {
    /* Each rotated coordinate is bounded by the sum of its half-extents.
     * Keep an allowance for rounding before falling back to the exact SAT. */
    float reach = a->hx + a->hy + b->hx + b->hy + 0.001f;
    if (fabsf(a->c.x - b->c.x) > reach || fabsf(a->c.y - b->c.y) > reach)
        return 0;
    float ac = a->psi == 0.0f ? 1.0f : cosf(a->psi);
    float as = a->psi == 0.0f ? 0.0f : sinf(a->psi);
    float bc = b->psi == 0.0f ? 1.0f : cosf(b->psi);
    float bs = b->psi == 0.0f ? 0.0f : sinf(b->psi);
    float dx = b->c.x - a->c.x, dy = b->c.y - a->c.y;
    float same = fabsf(ac * bc + as * bs);
    float across = fabsf(ac * bs - as * bc);
    float gaps[] = {
        fabsf(dx * ac + dy * as) - (a->hx + same * b->hx + across * b->hy),
        fabsf(dy * ac - dx * as) - (a->hy + across * b->hx + same * b->hy),
        fabsf(dx * bc + dy * bs) - (b->hx + same * a->hx + across * a->hy),
        fabsf(dy * bc - dx * bs) - (b->hy + across * a->hx + same * a->hy),
    };
    int near_boundary = 0;
    for (int i = 0; i < 4; ++i) {
        if (gaps[i] > 0.001f)
            return 0;
        if (gaps[i] >= -0.001f)
            near_boundary = 1;
    }
    if (!near_boundary)
        return 1;
    /* Preserve the original touching convention near a projection boundary. */
    const gdn_vec2_t axes[4] = {
        { ac,  as}, {-as, ac},
        { bc,  bs}, {-bs, bc},
    };
    gdn_vec2_t ca[4], cb[4];
    gdn_obb_corners(a, ca);
    gdn_obb_corners(b, cb);
    for (int i = 0; i < 4; ++i) {
        float amin, amax, bmin, bmax;
        amin = amax = ca[0].x * axes[i].x + ca[0].y * axes[i].y;
        bmin = bmax = cb[0].x * axes[i].x + cb[0].y * axes[i].y;
        for (int j = 1; j < 4; ++j) {
            float pa = ca[j].x * axes[i].x + ca[j].y * axes[i].y;
            float pb = cb[j].x * axes[i].x + cb[j].y * axes[i].y;
            if (pa < amin) amin = pa; else if (pa > amax) amax = pa;
            if (pb < bmin) bmin = pb; else if (pb > bmax) bmax = pb;
        }
        if (amax <= bmin || bmax <= amin) return 0;
    }
    return 1;
}

/* Closest point on OBB to disk centre, then distance test. */
float gdn_obb_disk_dist(const gdn_obb_t *o, gdn_vec2_t c) {
    float dx = c.x - o->c.x, dy = c.y - o->c.y;
    float cs = cosf(o->psi), sn = sinf(o->psi);
    /* rotate into local frame */
    float lx =  dx * cs + dy * sn;
    float ly = -dx * sn + dy * cs;
    float qx = fmaxf_(-o->hx, fminf_(o->hx, lx));
    float qy = fmaxf_(-o->hy, fminf_(o->hy, ly));
    float ex = lx - qx, ey = ly - qy;
    float d2 = ex * ex + ey * ey;
    /* if inside, return a negative stub (we don't need the exact magnitude) */
    if (lx > -o->hx && lx < o->hx && ly > -o->hy && ly < o->hy) return -1.0f;
    return sqrtf(d2);
}

int gdn_obb_disk_overlap(const gdn_obb_t *o, gdn_vec2_t c, float r) {
    return gdn_obb_disk_dist(o, c) < r;
}

int gdn_obb_disk_sweep(const gdn_obb_t *o, gdn_vec2_t start, gdn_vec2_t end, float radius) {
    float cs = o->psi == 0.0f ? 1.0f : cosf(o->psi);
    float sn = o->psi == 0.0f ? 0.0f : sinf(o->psi);
    float x = start.x - o->c.x, y = start.y - o->c.y;
    float dx = end.x - start.x, dy = end.y - start.y;
    const float origin[] = {x * cs + y * sn, y * cs - x * sn};
    const float direction[] = {dx * cs + dy * sn, dy * cs - dx * sn};
    const float bounds[] = {o->hx + radius, o->hy + radius};
    float enter = 0.0f, leave = 1.0f;
    for (int axis = 0; axis < 2; axis++) {
        if (direction[axis] == 0.0f) {
            if (fabsf(origin[axis]) > bounds[axis])
                return 0;
            continue;
        }
        float near = (-bounds[axis] - origin[axis]) / direction[axis];
        float far = (bounds[axis] - origin[axis]) / direction[axis];
        enter = fmaxf_(enter, fminf_(near, far));
        leave = fminf_(leave, fmaxf_(near, far));
        if (enter > leave)
            return 0;
    }
    return 1;
}

int gdn_ego_in_lane(float x, float y, float psi, float margin) {
    if (psi == 0.0f) {
        float centre = x + (GDN_VEH_FRONT_OH - GDN_VEH_REAR_OH) * 0.5f;
        return centre - GDN_VEH_LEN * 0.5f >= GDN_MAP_X_MIN + margin &&
               centre + GDN_VEH_LEN * 0.5f <= GDN_MAP_X_MAX - margin &&
               y - GDN_VEH_WID * 0.5f >= GDN_EGO_Y_MIN + margin &&
               y + GDN_VEH_WID * 0.5f <= GDN_EGO_Y_MAX - margin;
    }
    gdn_obb_t o;
    gdn_vec2_t corners[4];
    gdn_ego_obb(x, y, psi, &o);
    gdn_obb_corners(&o, corners);
    for (int i = 0; i < 4; ++i) {
        if (corners[i].x < GDN_MAP_X_MIN + margin) return 0;
        if (corners[i].x > GDN_MAP_X_MAX - margin) return 0;
        /* must be inside ego lane, not sidewalk, not across centre line */
        if (corners[i].y < GDN_EGO_Y_MIN + margin) return 0;
        if (corners[i].y > GDN_EGO_Y_MAX - margin) return 0;
    }
    return 1;
}

int gdn_point_in_oncoming(float x, float y) {
    return (x >= GDN_MAP_X_MIN && x <= GDN_MAP_X_MAX &&
            y >= GDN_ONCOMING_Y_MIN && y <= GDN_ONCOMING_Y_MAX);
}

int gdn_point_on_sidewalk(float x, float y) {
    if (x < GDN_MAP_X_MIN || x > GDN_MAP_X_MAX) return 0;
    if (y < GDN_SIDEWALK_S_YMAX) return 1;      /* south */
    if (y > GDN_SIDEWALK_N_YMIN) return 1;      /* north */
    return 0;
}
