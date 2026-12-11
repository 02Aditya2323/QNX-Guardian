/* Supervisor proposal path. Host harness supplies the clock and snapshots. */
#ifndef GDN_VALIDATION_H
#define GDN_VALIDATION_H
static int contact_latched(const gdn_plant_shm_t *s) {
    return s->contact && s->contact_tick > __atomic_load_n(&cleared_contact, __ATOMIC_ACQUIRE);
}
static float bus_gap(const gdn_plant_shm_t *s) {
    float gap = INFINITY, front = s->ego.x + GDN_VEH_FRONT_OH;
    for (unsigned i = 0; i < s->n_actors; i++) {
        const gdn_actor_t *a = &s->actors[i];
        if (a->type == GDN_ACTOR_BUS && (a->flags & 1) && a->x + a->shape_l / 2 >= front)
            gap = fminf(gap, fmaxf(0, a->x - a->shape_l / 2 - front));
    }
    return gap;
}
static uint32_t last_seq, cmd_id;
static double tokens = 10;
static uint64_t refill;
static int rate(void) {
    uint64_t n = gdn_now();
    if (!refill)
        refill = n;
    tokens = fmin(10, tokens + (n - refill) / 1e8);
    refill = n;
    if (tokens < 1)
        return 0;
    tokens -= 1;
    return 1;
}
static gdn_command_t translate(const gdn_proposal_t *p, const gdn_plant_shm_t *s) {
    gdn_command_t c = {{GDN_MSG_COMMAND, GDN_PROTO_VERSION, sizeof c},
                       ++cmd_id,
                       p->action,
                       s->ego.x,
                       s->ego.y,
                       p->x_target,
                       p->y_target,
                       p->speed,
                       1};
    if (p->action == GDN_ACT_FOLLOW_LANE || p->action == GDN_ACT_STOP_AT) {
        c.y0 = 1.75f;
        c.y1 = 1.75f;
    }
    if (p->action == GDN_ACT_STOP) {
        c.x1 = c.x0;
        c.y1 = c.y0;
        c.v_max = 0;
    }
    return c;
}
static uint32_t road_rule(const gdn_proposal_t *p, const gdn_plant_shm_t *s) {
    float front = s->ego.x + GDN_VEH_FRONT_OH;
    if (p->speed > gdn_zone_cap(&road, s->ego.x, p->x_target))
        return 14;
    float line = s->signal_stop_x - front;
    if (s->signal_state >= 2 && line >= 0 && p->x_target > s->signal_stop_x - .5f &&
        (s->signal_state == 3 || s->ego.v * s->ego.v / (2 * GDN_A_B) <= line))
        return 15;
    if (p->x_target - front >= bus_gap(s))
        return 16;
    return 0;
}
static uint32_t validate(const gdn_proposal_t *p, const gdn_plant_shm_t *s, const gdn_command_t *c,
                         uint32_t m) {
    if (PASSTHROUGH)
        return 0;

    if (p->action < 1 || p->action > 4 || p->lane_id > 1)
        return 3;
    if (p->reserved || p->lane_id != GDN_LANE_EGO)
        return 19;
    if (p->action == GDN_ACT_STOP)
        return 0;
    if (contact_latched(s))
        return 17;
    uint64_t until = __atomic_load_n(&quarantine_until, __ATOMIC_ACQUIRE);
    if (until && (gdn_now() < until || p->speed > GDN_V_REDUCED))
        return 18;
    if (!rate())
        return 12;
    if (!isfinite(p->x_target) || !isfinite(p->y_target) || !isfinite(p->speed))
        return 4;
    if (p->speed < 0 || p->speed > (m == 2 ? 2.78f : 8.33f) || p->x_target < 0 ||
        p->x_target > GDN_MAP_X_MAX || p->y_target < -2.5f || p->y_target > 9.5f)
        return 5;
    if (p->seq <= last_seq)
        return 6;
    last_seq = p->seq;
    /* state_seq increments twice per plant tick. Compare signed deltas and
     * actual plant timestamps, rejecting future as well as stale observations. */
    uint32_t current = __atomic_load_n(&truth->state_seq, __ATOMIC_ACQUIRE);
    if (p->state_seq_seen > current || current - p->state_seq_seen > (GDN_PLANT_HZ * 2u / 5u) ||
        !p->state_seq_seen)
        return 7;
    uint32_t world = road_rule(p, s);
    if (world)
        return world;
    if (m == 3)
        return 8;
    if (p->lane_id != 0 || c->y1 <= 0 || c->y1 >= 3.5f)
        return 9;
    float heading = atan2f(c->y1 - c->y0, c->x1 - c->x0) - s->ego.psi;
    if (fabsf(remainderf(heading, 6.283185307f)) > 0.35f)
        return 10;
    gdn_seg_t next = {c->x0, c->y0, c->x1, c->y1, c->v_max, 1};
    gdn_perc_t a[8];
    gdn_perc_set_t P = gdn_actors(s, a);
    gdn_dyn_state_t e = gdn_ego(s);
    uint32_t rule = 0;
    gdn_rollout(&e, s->last_setpoint.steer_rad, s->last_setpoint.accel_mps2, &previous, &next, m,
                &P, &rule);
    return rule;
}
#endif
