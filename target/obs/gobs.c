/* Observer drains full-rate rings to disk and emits a separate 30 Hz view.
 * Every ring is mapped read-only; recording never changes the safety state. */
#define _QNX_SOURCE
#include "gdn_evidence.h"
#include <arpa/inet.h>
#include <signal.h>
#include <sys/socket.h>
static volatile sig_atomic_t running = 1;
static void stop(int s) {
    (void)s;
    running = 0;
}
int main(void) {
    if (gdn_priority(70))
        return 1;
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    const char *names[] = {"plant",   "plant_rx",  "ctl",    "ctl_rx0",
                           "ctl_rx1", "decisions", "monitor"};
    const unsigned caps[] = {32768, 8192, 8192, 8192, 8192, 1024, 8192};
    gdn_log_t *rings[7];
    FILE *files[7];
    uint64_t cursors[7] = {0}, drops[7] = {0};
    for (int i = 0; i < 7; i++) {
        char path[128];
        snprintf(path, sizeof path, "/gdn_log_%s", names[i]);
        rings[i] = gdn_log_open(path, caps[i], i ? sizeof(gdn_event_t) : sizeof(gdn_wire_t), 0);
        snprintf(path, sizeof path, "/var/log/gdn/%s.bin", names[i]);
        files[i] = fopen(path, "wb");
        if (!rings[i] || !files[i]) {
            perror("recorder open");
            return 1;
        }
    }
    int sock = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(7100)};
    inet_pton(AF_INET, "10.0.2.2", &to.sin_addr);
    gdn_wire_t latest = {0};
    uint32_t mode = 3, reason = 1;
    uint64_t loops = 0;
    fprintf(stderr,
            "[gobs] ready plant_size=%u event_size=%u full-rate recording, "
            "telemetry=30Hz\n",
            (unsigned)sizeof(gdn_wire_t), (unsigned)sizeof(gdn_event_t));
    do {
        for (int i = 0; i < 7; i++) {
            uint64_t head = __atomic_load_n(&rings[i]->head, __ATOMIC_ACQUIRE);
            if (head - cursors[i] > rings[i]->cap) {
                drops[i] += head - cursors[i] - rings[i]->cap;
                cursors[i] = head - rings[i]->cap;
            }
            while (cursors[i] < head) {
                union {
                    gdn_wire_t w;
                    gdn_event_t e;
                } rec;
                size_t bytes = i ? sizeof rec.e : sizeof rec.w;
                int ok = gdn_log_read(rings[i], cursors[i], &rec, bytes);
                if (ok < 0) {
                    drops[i]++;
                    cursors[i]++;
                    continue;
                }
                if (!ok)
                    break;
                if (fwrite(&rec, bytes, 1, files[i]) != 1) {
                    perror("recorder write");
                    return 1;
                }
                if (!i)
                    latest = rec.w;
                else if (i == 2) {
                    mode = rec.e.code;
                    reason = (uint32_t)rec.e.data[2];
                } else if (i == 5) {
                    sendto(sock, &rec.e, sizeof rec.e, 0, (struct sockaddr *)&to, sizeof to);
                }
                cursors[i]++;
            }
            if (loops % 3 == 0 || !running) {
                if (fflush(files[i])) {
                    perror("recorder flush");
                    return 1;
                }
            }
        }
        latest.mode = mode;
        latest.reason = reason;
        if (latest.magic)
            sendto(sock, &latest, sizeof latest, 0, (struct sockaddr *)&to, sizeof to);
        loops++;
        if (!running)
            break;
        struct timespec nap = {0, 33333333};
        nanosleep(&nap, NULL);
    } while (1);
    FILE *stats = fopen("/var/log/gdn/recorder.json", "w");
    if (!stats)
        return 1;
    fprintf(stats, "{\"streams\":{");
    for (int i = 0; i < 7; i++) {
        fprintf(stats, "%s\"%s\":{\"records\":%llu,\"drops\":%llu}", i ? "," : "", names[i],
                (unsigned long long)cursors[i], (unsigned long long)drops[i]);
        fclose(files[i]);
    }
    fprintf(stats, "}}\n");
    fclose(stats);
    close(sock);
    return 0;
}
