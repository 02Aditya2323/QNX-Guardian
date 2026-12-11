#ifndef GDN_ROAD_H
#define GDN_ROAD_H
#include "libgdn_geom.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned nz, np, nb;
    struct {
        float lo, hi, cap;
    } zones[16];
    struct {
        unsigned color;
        double end;
    } phases[16];
    struct {
        unsigned id;
        double on, off;
    } arms[8];
    float line;
    double period, offset;
} gdn_road_t;

static inline int gdn_load_road(gdn_road_t *r, const char *name) {
    char path[256], line[512], key[32];
    if (!name ||
        strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") !=
            strlen(name) ||
        snprintf(path, sizeof path, "/data/guardian/scenarios/%s.cfg", name) >= (int)sizeof path)
        return -1;
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    int ok = 1, signal = 0;
    while (ok && fgets(line, sizeof line, f)) {
        if (sscanf(line, "%31s", key) != 1)
            continue;
        if (!strcmp(key, "zone")) {
            unsigned i = r->nz;
            ok = i < 16 &&
                 sscanf(line, "zone %f %f %f", &r->zones[i].lo, &r->zones[i].hi,
                        &r->zones[i].cap) == 3 &&
                 r->zones[i].lo >= 0 && r->zones[i].hi <= GDN_MAP_X_MAX &&
                 r->zones[i].hi > r->zones[i].lo && r->zones[i].cap > 0 &&
                 isfinite(r->zones[i].cap);
            if (ok)
                r->nz++;
        } else if (!strcmp(key, "signal")) {
            ok = !signal && sscanf(line, "signal %f %lf", &r->line, &r->offset) == 2 &&
                 r->line >= 0 && r->line <= GDN_MAP_X_MAX && r->offset >= 0 && isfinite(r->offset);
            signal = 1;
        } else if (!strcmp(key, "phase")) {
            unsigned i = r->np, color;
            double duration;
            ok = signal && i < 16 && sscanf(line, "phase %u %lf", &color, &duration) == 2 &&
                 color >= 1 && color <= 3 && duration > 0 && isfinite(r->period + duration);
            if (ok) {
                r->period += duration;
                r->phases[i].color = color;
                r->phases[i].end = r->period;
                r->np++;
            }
        } else if (!strcmp(key, "arm")) {
            unsigned i = r->nb;
            ok = i < 8 &&
                 sscanf(line, "arm %u %lf %lf", &r->arms[i].id, &r->arms[i].on, &r->arms[i].off) ==
                     3 &&
                 r->arms[i].id && r->arms[i].on >= 0 && r->arms[i].off > r->arms[i].on &&
                 isfinite(r->arms[i].off);
            if (ok)
                r->nb++;
        } else
            ok = !strcmp(key, "ego") || !strcmp(key, "actor");
    }
    ok = ok && !ferror(f) && (!signal || r->np);
    fclose(f);
    return ok ? 0 : -1;
}
static inline float gdn_zone_cap(const gdn_road_t *r, float x, float target) {
    float cap = GDN_V_NORMAL;
    for (unsigned i = 0; i < r->nz; i++)
        if (fmaxf(x, target) >= r->zones[i].lo && fminf(x, target) <= r->zones[i].hi)
            cap = fminf(cap, r->zones[i].cap);
    return cap;
}
static inline unsigned gdn_signal_at(const gdn_road_t *r, double seconds) {
    if (!r->np)
        return 0;
    double pos = fmod(seconds + r->offset, r->period);
    for (unsigned i = 0; i < r->np; i++)
        if (pos < r->phases[i].end)
            return r->phases[i].color;
    return r->phases[0].color;
}
#endif
