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
    float ac = cosf(a->psi), as = sinf(a->psi);
    float bc = cosf(b->psi), bs = sinf(b->psi);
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

int gdn_ego_in_lane(float x, float y, float psi, float margin) {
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
