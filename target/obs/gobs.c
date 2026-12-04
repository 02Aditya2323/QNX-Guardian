/* gobs — telemetry recorder + relay feed. Read-only wrt the TCB.
 * Reads /gdn_plant via seqlock at 30 Hz, UDP-casts a compact snapshot to
 * the host at 127.0.0.1:7100 (QEMU user-net; the Mac sees it at 10.0.2.2).
 *
 * Also writes the same records to /var/log/gdn/plant.bin (one record per
 * sample) so a run can be replayed from the target image.
 *
 * Priority 70 — read-only, below the TCB loop threads but above the AI line.
 */
#define _QNX_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <time.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <arpa/inet.h>
#include <sched.h>

#include "gdn_msg.h"
#include "gdn_state.h"
#include "libgdn/seqlock.h"

static volatile int g_run = 1;
static void on_sig(int s) { (void)s; g_run = 0; }

typedef struct __attribute__((packed)) {
    uint32_t magic;          /* 'GDNT' */
    uint32_t version;        /* 1 */
    uint64_t t_ns;
    uint64_t tick;
    float    ex, ey, epsi, ev, edelta, ea;
    float    last_steer, last_accel;
    uint32_t n_actors;
    struct __attribute__((packed)) {
        uint32_t id, type;
        float x, y, psi, v, L, W;
    } actors[GDN_MAX_ACTORS];
} wire_t;

int main(void) {
    signal(SIGINT, on_sig); signal(SIGTERM, on_sig);
    int fd = shm_open(GDN_SHM_PLANT, O_RDONLY, 0);
    if (fd < 0) { perror("shm_open"); return 1; }
    gdn_plant_shm_t *shm = mmap(NULL, sizeof *shm, PROT_READ, MAP_SHARED, fd, 0);
    if (shm == MAP_FAILED) { perror("mmap"); return 1; }
    close(fd);

    int s = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(7100) };
    inet_pton(AF_INET, "10.0.2.2", &to.sin_addr);        /* QEMU host */

    mkdir("/var/log/gdn", 0755);
    FILE *log = fopen("/var/log/gdn/plant.bin", "ab");

    fprintf(stderr, "[gobs] streaming to 10.0.2.2:7100 at 30 Hz\n");
    while (g_run) {
        wire_t w = { .magic = 0x474E4454u, .version = 1u };
        uint32_t start;
        for (int tries = 0; tries < 8; ++tries) {
            start = gdn_seq_read_begin(&shm->state_seq);
            w.t_ns = shm->t_truth_ns;
            w.tick = shm->tick;
            w.ex = shm->ego.x; w.ey = shm->ego.y; w.epsi = shm->ego.psi;
            w.ev = shm->ego.v; w.edelta = shm->ego.delta; w.ea = shm->ego.a;
            w.last_steer = shm->last_setpoint.steer_rad;
            w.last_accel = shm->last_setpoint.accel_mps2;
            uint32_t n = shm->n_actors; if (n > GDN_MAX_ACTORS) n = GDN_MAX_ACTORS;
            w.n_actors = n;
            for (uint32_t i = 0; i < n; ++i) {
                w.actors[i].id = shm->actors[i].id;
                w.actors[i].type = shm->actors[i].type;
                w.actors[i].x = shm->actors[i].x;
                w.actors[i].y = shm->actors[i].y;
                w.actors[i].psi = shm->actors[i].psi;
                w.actors[i].v = shm->actors[i].v;
                w.actors[i].L = shm->actors[i].shape_l;
                w.actors[i].W = shm->actors[i].shape_w;
            }
            if (!gdn_seq_read_retry(&shm->state_seq, start)) break;
        }
        sendto(s, &w, sizeof w, 0, (struct sockaddr *)&to, sizeof to);
        if (log) { fwrite(&w, sizeof w, 1, log); fflush(log); }
        struct timespec ts = { 0, 33333333L };    /* ~30 Hz */
        nanosleep(&ts, NULL);
    }
    if (log) fclose(log);
    return 0;
}
