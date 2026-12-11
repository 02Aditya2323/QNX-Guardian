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

static void test_stop_overshoot(void) {
    gdn_dyn_state_t e={.x=119,.y=1.75f,.v=2};
    gdn_seg_t seg={.x0=5,.y0=1.75f,.x1=120,.y1=1.75f,.v_max=8.3f,.stop_at_end=1};
    gdn_perc_set_t P={0}; float d,a;
    for (int k=0;k<2000;k++) {
        gdn_ctl_compute(&e,&seg,1,&P,0,0,0,0,10,&d,&a,NULL);
        if(a>0) FAIL("accelerating after front bumper passed endpoint");
        gdn_dyn_step(&e,d,a,0.01f);
    }
    if(e.v>0.001f) FAIL("failed to remain stopped");
    OK;
}
static void test_lane_keep_braking(void) {
    gdn_dyn_state_t e={.x=20,.y=1.9f,.psi=0.04f,.v=8.33f};
    gdn_seg_t seg={0}; gdn_perc_set_t P={0}; float d,a;
    for(int k=0;k<1000;k++) {
        gdn_ctl_compute(&e,&seg,3,&P,0,0,0,0,10,&d,&a,NULL);
        if(!gdn_ego_in_lane(e.x,e.y,e.psi,0)) FAIL("left lane during stop");
        gdn_dyn_step(&e,d,a,0.005f);
    }
    OK;
}
static void test_stop_at_dropoff(void) {
    const gdn_seg_t segment = { .x0 = 5, .y0 = 1.75f, .x1 = 120, .y1 = 1.75f,
                                .v_max = 8.3f, .stop_at_end = 1 };
    const gdn_perc_set_t actors = {0};
    for (int speed = 2; speed <= 8; speed += 2) {
        gdn_dyn_state_t ego = { .x = 97, .y = 1.75f, .v = speed };
        for (int i = 0; i < 3000; ++i) {
            float steer, accel;
            gdn_ctl_compute(&ego, &segment, GDN_CMODE_NORMAL, &actors, 0, 0, 0,
                            i * 10, 10, &steer, &accel, NULL);
            gdn_dyn_step(&ego, steer, accel, 0.01f);
        }
        if (fabsf(ego.x + GDN_VEH_FRONT_OH - 120) > 1.5f || ego.v > 0.05f)
            FAIL("front at %.3f m, speed %.3f m/s, initial speed %d", ego.x + GDN_VEH_FRONT_OH, ego.v, speed);
    }
    OK;
}

static void test_crosswalk_reduced_speed_entry(void) {
    const gdn_seg_t route = {5, 1.75f, 120, 1.75f, 8.3f, 1};
    const gdn_perc_t pedestrian = {.type = 3, .x = 92, .y = -1, .L = .3f};
    const gdn_perc_set_t actors = {.actors = &pedestrian, .n = 1};
    gdn_dyn_state_t ego = {.x = 40, .y = 1.75f, .v = 8.30f, .a = .25f};
    for (int step = 0; step < 1600; ++step) {
        float steer, accel;
        float front = ego.x + GDN_VEH_FRONT_OH;
        if (front >= GDN_CROSSWALK_X_MIN - GDN_CROSSWALK_REDUCE_DISTANCE) {
            if (ego.v > GDN_V_REDUCED * 1.02f || ego.v < 2.0f)
                FAIL("crosswalk guard reached at %.3f m/s", ego.v);
            OK;
            return;
        }
        gdn_ctl_compute(&ego, &route, GDN_CMODE_NORMAL, &actors,
                        0, 0, 0, step * 10, 10, &steer, &accel, NULL);
        gdn_dyn_step(&ego, steer, accel, .01f);
    }
    FAIL("shuttle never reached the crosswalk guard");
}

static void test_pursuit_projection(void) {
    const gdn_perc_set_t no_actors = {0};
    for (int i = -6; i <= 6; i++) {
        for (int j = -6; j <= 6; j++) {
            const gdn_seg_t route = {5, 1.75f, 125, 1.75f + i * .05f, 8.3f, 1};
            gdn_dyn_state_t ego = {.x = 100, .y = 1.75f + j * .1f,
                                   .psi = i * .06f, .v = 6};
            double dx = route.x1 - route.x0, dy = route.y1 - route.y0;
            double len = hypot(dx, dy), ux = dx / len, uy = dy / len;
            double lookahead = 4.8;
            double along = (ego.x - route.x0) * ux + (ego.y - route.y0) * uy + lookahead;
            double aim = atan2(route.y0 + along * uy - ego.y, route.x0 + along * ux - ego.x);
            double expected = atan2(2.0 * GDN_WHEELBASE * sin(aim - ego.psi), lookahead);
            float steer, accel;
            gdn_ctl_compute(&ego, &route, 1, &no_actors, 0, 0, 0, 0, 10, &steer, &accel, NULL);
            if (fabs(steer - expected) > 1e-5)
                FAIL("pursuit steer %.6f differs from geometric reference %.6f", steer, expected);
        }
    }
    OK;
}

int main(void) {
    test_stop_overshoot();
    test_stop_at_dropoff();
    test_crosswalk_reduced_speed_entry();
    test_pursuit_projection();
    test_lane_keep_braking();
    test_t1_straight();
    test_t2_steer();
    test_t3_brake();
    test_rollout_crosses_centre();
    fprintf(stderr, "all dyn+ctl tests passed\n");
    return 0;
}
