#include "libgdn_dyn.h"

static inline float clampf(float x, float lo, float hi) {
    return x < lo ? lo : (x > hi ? hi : x);
}

/* Semi-implicit Euler per CLAUDE.md §4.1:
 *   δ  += clamp((δ_cmd − δ)/τ_δ, ±0.6) · dt ;   δ = clamp(δ, ±0.50)
 *   a  += ((clamp(a_cmd, −6.0, 2.5)) − a)/τ_a · dt
 *   v   = max(0, v + a·dt)
 *   ψ  += (v / L) · tan(δ) · dt
 *   x  += v·cos(ψ)·dt ;   y += v·sin(ψ)·dt
 * (The v/x/y updates use the already-advanced v and ψ.)
 */
void gdn_dyn_step(gdn_dyn_state_t *s, float delta_cmd, float accel_cmd, float dt) {
    float a_cmd = clampf(accel_cmd, GDN_A_MIN, GDN_A_MAX);
    float ddot  = clampf((delta_cmd - s->delta) / GDN_TAU_DELTA, -GDN_DELTA_RATE, +GDN_DELTA_RATE);
    s->delta   = clampf(s->delta + ddot * dt, -GDN_DELTA_MAX, +GDN_DELTA_MAX);
    s->a       = s->a + ((a_cmd - s->a) / GDN_TAU_A) * dt;
    s->v       = s->v + s->a * dt;
    if (s->v < 0.0f) s->v = 0.0f;
    s->psi    += (s->v / GDN_WHEELBASE) * tanf(s->delta) * dt;
    s->x      += s->v * cosf(s->psi) * dt;
    s->y      += s->v * sinf(s->psi) * dt;
}
