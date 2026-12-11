/* Host-side unit tests for libgdn_geom. Compile with clang on the Mac — same
 * sources as on QNX. CLAUDE.md §20.7 acceptance.
 *
 *   clang -O2 -I target/common tests/host/test_geom.c \
 *         target/common/libgdn_geom.c -lm -o build-host/test_geom
 */
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "libgdn_geom.h"

#define FAIL(fmt, ...) do { fprintf(stderr, "FAIL %s:%d " fmt "\n", __func__, __LINE__, ##__VA_ARGS__); abort(); } while(0)
#define OK   fprintf(stderr, "ok  %s\n", __func__)

static int near(float a, float b, float tol) {
    return fabsf(a - b) <= tol;
}

static void test_d_req(void) {
    /* At 30 km/h: 8.33·0.35 + 8.33²/10 + 2 ≈ 11.85 */
    float d30 = gdn_d_req(8.33f);
    if (!near(d30, 11.85f, 0.05f)) FAIL("d_req(8.33)=%.3f", d30);
    /* At 10 km/h: 2.78·0.35 + 2.78²/10 + 2 ≈ 3.75 */
    float d10 = gdn_d_req(2.78f);
    if (!near(d10, 3.75f, 0.05f)) FAIL("d_req(2.78)=%.3f", d10);
    OK;
}

static void test_ego_obb_centre(void) {
    /* Ego at origin, heading 0. Centre offset should be +1.25 along x. */
    gdn_obb_t o;
    gdn_ego_obb(0.0f, 0.0f, 0.0f, &o);
    if (!near(o.c.x, 1.25f, 1e-3f)) FAIL("centre.x=%.3f", o.c.x);
    if (!near(o.c.y, 0.0f,  1e-3f)) FAIL("centre.y=%.3f", o.c.y);
    if (!near(o.hx,  2.25f, 1e-3f)) FAIL("hx=%.3f", o.hx);
    if (!near(o.hy,  0.9f,  1e-3f)) FAIL("hy=%.3f", o.hy);
    OK;
}

static void test_obb_corners_at_origin(void) {
    gdn_obb_t o = { .c = {0,0}, .hx = 1.0f, .hy = 0.5f, .psi = 0.0f };
    gdn_vec2_t c[4];
    gdn_obb_corners(&o, c);
    /* FL, FR, RR, RL */
    if (!near(c[0].x, 1.0f, 1e-5f) || !near(c[0].y, 0.5f, 1e-5f)) FAIL("FL");
    if (!near(c[1].x, 1.0f, 1e-5f) || !near(c[1].y,-0.5f, 1e-5f)) FAIL("FR");
    if (!near(c[2].x,-1.0f, 1e-5f) || !near(c[2].y,-0.5f, 1e-5f)) FAIL("RR");
    if (!near(c[3].x,-1.0f, 1e-5f) || !near(c[3].y, 0.5f, 1e-5f)) FAIL("RL");
    OK;
}

static void test_obb_overlap(void) {
    gdn_obb_t a = { .c = {0,0}, .hx = 1, .hy = 1, .psi = 0 };
    gdn_obb_t b = { .c = {3,0}, .hx = 1, .hy = 1, .psi = 0 };
    if (gdn_obb_overlap(&a, &b)) FAIL("far apart overlap?");
    b.c.x = 1.5f;
    if (!gdn_obb_overlap(&a, &b)) FAIL("close overlap missed");
    b.c.x = 2.0f;
    if (gdn_obb_overlap(&a, &b)) FAIL("touching boxes overlap");
    b.c.x = 1.9999f;
    if (!gdn_obb_overlap(&a, &b)) FAIL("narrow overlap missed");
    /* rotate b 45° — should still overlap when close enough */
    b.c.x = 1.0f; b.psi = 0.78539816f;   /* 45° */
    if (!gdn_obb_overlap(&a, &b)) FAIL("rotated close overlap");
    OK;
}

static void test_ego_in_lane(void) {
    /* Centre of ego lane, straight — must be inside with 0.25 margin.
     * But note our ego is 1.8 m wide and ego lane is 3.5 m, so max margin ~0.85. */
    if (!gdn_ego_in_lane(50.0f, 1.75f, 0.0f, 0.25f)) FAIL("centre not inside");
    /* y = 2.60 => corners at 2.60 ± 0.9 = 1.70..3.50 — within margin? no: 3.50 is exactly at the line */
    if ( gdn_ego_in_lane(50.0f, 2.70f, 0.0f, 0.25f)) FAIL("near centre line should be rejected");
    /* heading 0.3 rad near centre line sweeps a corner across */
    if ( gdn_ego_in_lane(50.0f, 2.40f, 0.30f, 0.25f)) FAIL("tilted near line should be rejected");
    OK;
}

static void test_pedestrian_sweep(void) {
    gdn_obb_t corridor = {.c = {5, 0}, .hx = 2, .hy = 1};
    if (!gdn_obb_disk_sweep(&corridor, (gdn_vec2_t){5, -2}, (gdn_vec2_t){5, 2}, .3f))
        FAIL("missed a pedestrian crossing between endpoints");
    if (gdn_obb_disk_sweep(&corridor, (gdn_vec2_t){5, -2}, (gdn_vec2_t){5, -4}, .3f))
        FAIL("pedestrian moving away should stay clear");
    corridor.psi = 1.57079633f;
    if (gdn_obb_disk_sweep(&corridor, (gdn_vec2_t){7, -2}, (gdn_vec2_t){7, 2}, .3f))
        FAIL("rotated corridor extended laterally");
    OK;
}

static void test_point_classifiers(void) {
    if (!gdn_point_in_oncoming(50, 5.25f)) FAIL("oncoming centre");
    if ( gdn_point_in_oncoming(50, 1.75f)) FAIL("ego treated as oncoming");
    if (!gdn_point_on_sidewalk(50, -1.0f)) FAIL("south sidewalk");
    if (!gdn_point_on_sidewalk(50,  8.0f)) FAIL("north sidewalk");
    if ( gdn_point_on_sidewalk(50,  5.25f)) FAIL("oncoming treated as sidewalk");
    OK;
}

static void test_corridor(void) {
    /* At 30 km/h heading east, corridor extends d_req ≈ 11.85 m ahead of front bumper. */
    gdn_obb_t o;
    gdn_braking_corridor(0.0f, 1.75f, 0.0f, 8.33f, 0.6f, &o);
    float d = gdn_d_req(8.33f);
    /* front bumper at x = 3.5, corridor centre at 3.5 + d/2 */
    if (!near(o.c.x, 3.5f + d * 0.5f, 1e-2f)) FAIL("corridor centre %.3f vs %.3f", o.c.x, 3.5f + d*0.5f);
    if (!near(o.hx,  d * 0.5f,         1e-2f)) FAIL("corridor hx");
    if (!near(o.hy, (GDN_VEH_WID + 0.6f) * 0.5f, 1e-3f)) FAIL("corridor hy");
    OK;
}

int main(void) {
    test_d_req();
    test_ego_obb_centre();
    test_obb_corners_at_origin();
    test_obb_overlap();
    test_ego_in_lane();
    test_pedestrian_sweep();
    test_point_classifiers();
    test_corridor();
    fprintf(stderr, "all geom tests passed\n");
    return 0;
}
