/* Deterministic, in-process exercise of the production translator and rule engine. */
#define GDN_HOST_TEST
#include "gdn_projection.h"
#include "gdn_road.h"
#include "gdn_rollout.h"
#include "gdn_state.h"
#include <assert.h>
#include <stddef.h>
#include <time.h>
#define PASSTHROUGH 0
static gdn_road_t road;
static gdn_plant_shm_t state, *truth = &state;
static uint64_t cleared_contact, quarantine_until, now;
static uint64_t gdn_now(void) { return now; }
static gdn_seg_t previous = {5, 1.75f, 9, 1.75f, 0, 1};
#include "gdn_validation.h"
static uint32_t seed = 5021;
static uint32_t random32(void) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    return seed ^= seed << 5;
}
static uint32_t check(gdn_proposal_t p) {
    now += 1000000000;
    p.seq = last_seq + 1;
    gdn_command_t c = translate(&p, &state);
    return validate(&p, &state, &c, 1);
}
int main(void) {
    state.state_seq = 100;
    state.ego = (gdn_ego_t){.x = 5, .y = 1.75f};
    gdn_proposal_t p = {
        .action = 1, .state_seq_seen = 100, .x_target = 12, .y_target = 1.75f, .speed = 1};
    assert(check(p) == 0);
    road.nz = 1;
    road.zones[0].lo = 8;
    road.zones[0].hi = 15;
    road.zones[0].cap = .5f;
    assert(check(p) == 14);
    road.nz = 0;
    state.signal_state = 3;
    state.signal_stop_x = 10;
    assert(check(p) == 15);
    state.signal_state = 1;
    assert(check(p) == 0);
    state.n_actors = 1;
    state.actors[0] =
        (gdn_actor_t){.type = 4, .x = 12, .y = 6, .shape_l = 2, .shape_w = 1, .flags = 1};
    assert(check(p) == 16);
    state.n_actors = 0;
    assert(check(p) == 0);
    state.contact = 3;
    state.contact_tick = 1;
    assert(check(p) == 17);
    cleared_contact = 1;
    assert(check(p) == 0);
    quarantine_until = now + 2000000000;
    assert(check(p) == 18);
    assert(check(p) == 0);
    p.reserved = 1;
    assert(check(p) == 19);
    p.reserved = 0;
    assert(check(p) == 0);
    quarantine_until = 0;
    uint32_t accepted = 0;
    clock_t start = clock();
    for (unsigned i = 0; i < 1000000; i++) {
        /* Vary trusted facts independently of the proposal mutations. */
        road.nz = i%7==0;
        state.signal_state = i%11==0 ? 3 : 1;
        state.n_actors = i%13==0;
        state.contact_tick = i%17==0 ? 2 : 1;
        quarantine_until = i%19==0 ? now+2000000000ull : 0;
        gdn_proposal_t q = p;
        if (i % 2) {
            unsigned char *bytes = (unsigned char *)&q;
            for (size_t j = 0; j < sizeof q; j++)
                bytes[j] = (unsigned char)random32();
        } else {
            unsigned char *bytes = (unsigned char *)&q;
            size_t offset = offsetof(gdn_proposal_t, action) +
                            random32() % (sizeof q - offsetof(gdn_proposal_t, action));
            bytes[offset] ^= (unsigned char)(random32() | 1);
        }
        if (!check(q)) {
            accepted++;
            assert(q.reserved == 0 && q.lane_id == 0 && q.action >= 1 && q.action <= 4);
            if (q.action != 4) {
                assert(isfinite(q.speed) && q.speed >= 0 && q.speed <= GDN_V_NORMAL);
                assert(state.contact_tick <= cleared_contact && !quarantine_until);
                if (road.nz && q.x_target>=8) assert(q.speed<=.5f);
                if (state.signal_state==3) assert(q.x_target<=9.5f);
                if (state.n_actors) assert(q.x_target<11);
                if (q.action==GDN_ACT_GOTO) assert(q.y_target>0 && q.y_target<3.5f);
                assert(q.x_target >= 0 && q.x_target <= 140 && q.state_seq_seen == 100);
            }
        }
    }
    printf("inputs=1000000 accepted=%u elapsed_cpu_s=%.3f\n", accepted,
           (double)(clock() - start) / CLOCKS_PER_SEC);
}
