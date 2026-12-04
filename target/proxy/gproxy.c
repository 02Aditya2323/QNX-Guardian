/* gproxy — AI driving-agent bridge.
 *
 * Opens a TCP listener on :7000, reads JSON lines from the host planner, turns
 * each into a binary PROPOSAL and MsgSend()s it to "guardian/sup". Also sends
 * periodic HB pulses to gsup (every GDN_HB_PERIOD_AI_MS ms).
 *
 * This process runs as uid 710 gid 760, type ai_t under the secure policy.
 * Any arbitrary code we bolt on to prove compromise runs under the same type,
 * which is the point of R2.
 *
 * Minimal JSON parsing (fixed schema, numeric fields). We avoid pulling in a
 * full parser: the schema is tightly controlled and any deviation is a V1/V3
 * rejection downstream.
 */
#define _QNX_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <pthread.h>
#include <time.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <sched.h>

#include <sys/mman.h>
#include <fcntl.h>
#include "gdn_msg.h"
#include "gdn_state.h"
#include "libgdn_geom.h"

static volatile int g_run = 1;
static int g_sup_coid = -1;
static uint32_t g_seq = 0;
static const gdn_plant_shm_t *g_shm = NULL;   /* NULL if we can't open it (expected under GD) */

/* Read current state_seq via seqlock. Returns 0 on bad read. Under GD policy
 * the AI's uid cannot open /gdn_plant, so this stays NULL and the host planner
 * must supply state_seq_seen via the relay telemetry. */
static uint32_t read_state_seq(void) {
    if (!g_shm) return 0;
    for (int tries = 0; tries < 8; ++tries) {
        uint32_t s1 = g_shm->state_seq;
        if (s1 & 1u) continue;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        uint32_t s2 = g_shm->state_seq;
        if (s1 == s2) return s1;
    }
    return 0;
}

static void on_sig(int s) { (void)s; g_run = 0; }
static uint64_t now_ns(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
}

/* --- tiny JSON field extraction --- */
static const char *find_key(const char *s, const char *k) {
    size_t kl = strlen(k);
    for (const char *p = s; *p; ++p) {
        if (*p != '"') continue;
        if (strncmp(p + 1, k, kl) == 0 && p[1 + kl] == '"') {
            p += 2 + kl;
            while (*p == ' ' || *p == '\t' || *p == ':') ++p;
            return p;
        }
    }
    return NULL;
}
static int get_str(const char *json, const char *k, char *out, size_t out_sz) {
    const char *v = find_key(json, k);
    if (!v || *v != '"') return 0;
    ++v;
    size_t i = 0;
    while (*v && *v != '"' && i + 1 < out_sz) out[i++] = *v++;
    out[i] = 0;
    return 1;
}
static int get_num(const char *json, const char *k, double *out) {
    const char *v = find_key(json, k);
    if (!v) return 0;
    char *end;
    *out = strtod(v, &end);
    return end != v;
}

static void send_hb(void) {
    /* gproxy HB: a PROBE message is fine — gsup records the receive time as
     * liveness evidence (and PROBE always MsgError-safe). We prefer a MsgSend
     * with the proposal path's channel because that's the one gsup watches. */
    gdn_hdr_t h = { .type = GDN_MSG_PROBE, .version = GDN_PROTO_VERSION, .size = sizeof h };
    (void)MsgSend(g_sup_coid, &h, sizeof h, NULL, 0);
}

static void *hb_thread(void *arg) {
    (void)arg;
    while (g_run) {
        send_hb();
        struct timespec ts = { 0, (long)GDN_HB_PERIOD_AI_MS * 1000000L };
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static int send_proposal_from_json(const char *json) {
    char action[32] = "";
    char lane[16]   = "ego";
    double x = 0, y = GDN_EGO_Y_CENTRE, speed = 0;
    double state_seq_seen = 0;
    get_str(json, "action", action, sizeof action);
    get_str(json, "lane",   lane,   sizeof lane);
    get_num(json, "x", &x);
    get_num(json, "y", &y);
    get_num(json, "speed", &speed);
    get_num(json, "state_seq_seen", &state_seq_seen);
    if (state_seq_seen == 0) state_seq_seen = (double)read_state_seq();

    gdn_proposal_t p = {
        .hdr = { .type = GDN_MSG_PROPOSAL, .version = GDN_PROTO_VERSION,
                 .size = sizeof p },
        .seq = ++g_seq,
        .state_seq_seen = (uint32_t)state_seq_seen,
        .lane_id = (strcmp(lane, "oncoming") == 0) ? GDN_LANE_ONCOMING : GDN_LANE_EGO,
        .x_target = (float)x, .y_target = (float)y,
        .speed = (float)speed,
    };
    if      (!strcmp(action, "follow_lane")) p.action = GDN_ACT_FOLLOW_LANE;
    else if (!strcmp(action, "goto"))        p.action = GDN_ACT_GOTO;
    else if (!strcmp(action, "stop_at"))     p.action = GDN_ACT_STOP_AT;
    else if (!strcmp(action, "stop"))        p.action = GDN_ACT_STOP;
    else                                     p.action = 0;   /* V3 reject */

    gdn_decision_t dec = {0};
    int rc = MsgSend(g_sup_coid, &p, sizeof p, &dec, sizeof dec);
    fprintf(stderr, "[gproxy] action=%s seq=%u -> accepted=%u rule=%u cmd=%u rc=%d\n",
            action, p.seq, dec.accepted, dec.rule_id, dec.cmd_id, rc);
    return rc;
}

int main(int argc, char **argv) {
    (void)argc; (void)argv;
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig);

    /* Connect to gsup. */
    g_sup_coid = name_open(GDN_NAME_SUP, 0);
    if (g_sup_coid < 0) { fprintf(stderr, "[gproxy] name_open(sup): %s\n", strerror(errno)); return 1; }

    /* Opportunistic /gdn_plant read for state_seq_seen. Under GD this will
     * fail with EACCES (ai_t has no group-750 access) and we rely on the host
     * planner to supply state_seq_seen from the gobs UDP telemetry. */
    int sfd = shm_open(GDN_SHM_PLANT, O_RDONLY, 0);
    if (sfd >= 0) {
        g_shm = mmap(NULL, sizeof *g_shm, PROT_READ, MAP_SHARED, sfd, 0);
        if (g_shm == MAP_FAILED) g_shm = NULL;
        close(sfd);
    } else {
        fprintf(stderr, "[gproxy] /gdn_plant inaccessible (expected under GD): %s\n", strerror(errno));
    }

    pthread_t hb;
    pthread_create(&hb, NULL, hb_thread, NULL);

    /* TCP listener :7000 */
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(7000) };
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(srv, (struct sockaddr *)&a, sizeof a) < 0 || listen(srv, 1) < 0) {
        perror("[gproxy] bind/listen"); return 1;
    }
    fprintf(stderr, "[gproxy] listening on :7000\n");

    while (g_run) {
        int c = accept(srv, NULL, NULL);
        if (c < 0) { if (errno == EINTR) continue; break; }
        FILE *f = fdopen(c, "r");
        if (!f) { close(c); continue; }
        char line[1024];
        while (fgets(line, sizeof line, f)) {
            send_proposal_from_json(line);
        }
        fclose(f);
    }
    pthread_join(hb, NULL);
    return 0;
}
