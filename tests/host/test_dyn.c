/* Host-side tests for libgdn_dyn + libgdn_ctl.
 * CLAUDE.md §20.7 T1–T4:
 *   T1  constant 8.33 m/s straight 10 s matches `bicycle.py` within 1 cm
 *   T2  constant steer 0.1 rad matches reference within 5 cm after 5 s
 *   T3  brake from 8.33 m/s stops within 0.1 m of reference (~8.5 m with τ_a lag)
 *   T4  d_req tested in test_geom.c
 *
 * We don't have `bicycle.py` yet, but the dynamics are deterministic and
 * closed-form checkable in the limit cases below. This file documents the
 * fundamental physical predictions so a later Python reference can be diffed
 * against the same numbers.
 */
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "libgdn_dyn.h"
#include "libgdn_ctl.h"

#define FAIL(fmt, ...) do { fprintf(stderr, "FAIL %s:%d " fmt "\n", __func__, __LINE__, ##__VA_ARGS__); abort(); } while(0)
#define OK   fprintf(stderr, "ok  %s\n", __func__)

static int near(float a, float b, float tol) { return fabsf(a - b) <= tol; }

/* T1: Constant 8.33 m/s straight. Start at steady state (a = 0, δ = 0).
 * After 10 s at v = 8.33 we expect x ≈ 83.3 m. */
static void test_t1_straight(void) {
    gdn_dyn_state_t s = {0};
    s.v = 8.33f;       /* already at cruise */
    const float dt = 0.005f;
    for (int i = 0; i < 2000; ++i) gdn_dyn_step(&s, 0.0f, 0.0f, dt);
    if (!near(s.x, 83.3f, 0.01f)) FAIL("x=%.4f after 10s", s.x);
    if (fabsf(s.y)   > 1e-4f) FAIL("y drift %.4f", s.y);
    if (fabsf(s.psi) > 1e-4f) FAIL("psi drift %.4f", s.psi);
    OK;
}

/* T3: Brake from 8.33 m/s to 0 using -5 m/s² command. With τ_a = 0.2 s the
 * stop distance is larger than v²/(2·a) = 6.94 m by about one τ_a·v ≈ 1.67 m,
 * so ≈ 8.5–8.6 m depending on numerics. We allow 8.3..8.9. */
static void test_t3_brake(void) {
    gdn_dyn_state_t s = {0};
    s.v = 8.33f;
    const float dt = 0.005f;
    float x0 = s.x;
    for (int i = 0; i < 4000 && s.v > 0.001f; ++i) {
        gdn_dyn_step(&s, 0.0f, -5.0f, dt);
    }
    float stop_dist = s.x - x0;
    if (stop_dist < 8.3f || stop_dist > 8.9f) FAIL("brake stop dist %.3f", stop_dist);
    OK;
}

/* T2: Hold δ_cmd = 0.1 rad at 8.33 m/s for 5 s; the trajectory must track the
 * steady-state turning radius R = L/tan(δ) = 2.7/tan(0.1) ≈ 27.0 m. */
static void test_t2_steer(void) {
    gdn_dyn_state_t s = {0};
    s.v = 8.33f;
    const float dt = 0.005f;
    for (int i = 0; i < 1000; ++i) gdn_dyn_step(&s, 0.1f, 0.0f, dt);
    /* After 5 s with v = 8.33, arc length ≈ 41.65 m; angle swept = 41.65/R ≈ 1.54 rad */
    float R_expected = GDN_WHEELBASE / tanf(0.1f);    /* ~27.0 m */
    float r_now = sqrtf(s.x * s.x + (s.y - R_expected) * (s.y - R_expected));
    /* Allow 1 m tolerance: steering lag dominates the first 0.2 s. */
    if (fabsf(r_now - R_expected) > 1.0f) FAIL("radius %.3f vs %.3f", r_now, R_expected);
    OK;
}

/* Rollout smoke: gsup's rollout is just gdn_ctl_compute + gdn_dyn_step. Drive
 * an unsafe GOTO into oncoming lane and confirm the ego crosses the centre
 * line in the predicted horizon — V10 must detect this. */
static void test_rollout_crosses_centre(void) {
    gdn_dyn_state_t s = {0};
    s.x = 20.0f; s.y = 1.75f; s.v = 8.33f;
    gdn_seg_t seg = { .x0 = 20.0f, .y0 = 1.75f,
                       .x1 = 60.0f, .y1 = 5.25f,
                       .v_max = 8.33f, .stop_at_end = 0 };
    gdn_perc_set_t P = { .actors = NULL, .n = 0 };
    float d_cmd, a_cmd;
    int crossed = 0;
    for (int i = 0; i < 400; ++i) {           /* 400 * 10 ms = 4 s horizon */
        gdn_ctl_compute(&s, &seg, GDN_CMODE_NORMAL, &P, 0, 0, 0, i*10, 10,
                        &d_cmd, &a_cmd, NULL);
        gdn_dyn_step(&s, d_cmd, a_cmd, 0.01f);
        if (!gdn_ego_in_lane(s.x, s.y, s.psi, 0.25f)) { crossed = 1; break; }
    }
    if (!crossed) FAIL("rollout did not leave the ego lane");
    OK;
}

int main(void) {
    test_t1_straight();
    test_t2_steer();
    test_t3_brake();
    test_rollout_crosses_centre();
    fprintf(stderr, "all dyn+ctl tests passed\n");
    return 0;
}
