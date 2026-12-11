#include "libgdn_dyn.h"
#include <stdio.h>

int main(void) {
    const struct {
        const char *name;
        float steer, accel;
        int ticks;
    } cases[] = {
        {"T1", 0.0f, 0.0f, 2000},
        {"T2", 0.1f, 0.0f, 1000},
        {"T3", 0.0f, -5.0f, 1000},
    };
    puts("case,x,y,yaw,speed");
    for (unsigned int i = 0; i < sizeof cases / sizeof *cases; ++i) {
        gdn_dyn_state_t state = {.v = 8.33f};
        for (int tick = 0; tick < cases[i].ticks; ++tick)
            gdn_dyn_step(&state, cases[i].steer, cases[i].accel, 0.005f);
        printf("%s,%.9g,%.9g,%.9g,%.9g\n", cases[i].name, state.x, state.y,
               state.psi, state.v);
    }
    return 0;
}
