/* Administrative lifecycle test for the simulator processes in our QNX guest. */
#define _QNX_SOURCE
#include "gdn_runtime.h"
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int wait_for_tick(const char *value, pid_t pid) {
    char *end;
    errno = 0;
    unsigned long long tick = strtoull(value, &end, 10);
    if (errno || end == value || *end || value[0] == '-' || !tick)
        return -1;
    const gdn_plant_shm_t *plant = gdn_shm(GDN_SHM_PLANT, sizeof *plant, 0);
    if (!plant)
        return -1;
    const struct timespec fast = {0, 1000000};
    const struct timespec slow = {0, 25000000};
    const uint64_t deadline = gdn_now() + 60000000000ull;
    while (gdn_now() < deadline) {
        gdn_plant_shm_t state;
        if (!gdn_snapshot(plant, &state)) {
            nanosleep(&fast, NULL);
            continue;
        }
        if (state.tick >= tick)
            return kill(pid, 0);
        nanosleep(tick - state.tick > 8 ? &slow : &fast, NULL);
    }
    return -1;
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--clear")) {
        unsigned type = !strcmp(argv[2], "contact")      ? GDN_CLEAR_CONTACT
                        : !strcmp(argv[2], "quarantine") ? GDN_CLEAR_QUARANTINE
                                                         : 0;
        if (!type)
            return 2;
        int co = name_open(GDN_NAME_ADMIN, 0);
        if (co < 0) {
            perror("operator channel");
            return 1;
        }
        gdn_hdr_t msg = {type, GDN_PROTO_VERSION, sizeof msg};
        int rc = gdn_send(co, &msg, sizeof msg, NULL, 0);
        if (rc < 0)
            perror("clear");
        name_close(co);
        return rc < 0;
    }
    if ((argc != 3 && argc != 4) || (strcmp(argv[1], "crash") && strcmp(argv[1], "hang")))
        return 2;
    char *end;
    errno = 0;
    long pid = strtol(argv[2], &end, 10);
    if (errno || *end || pid < 2 || (long)(pid_t)pid != pid)
        return 2;
    if (argc == 4 && wait_for_tick(argv[3], (pid_t)pid))
        return 2;

    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now))
        return 2;
    uint64_t time_ns = (uint64_t)now.tv_sec * 1000000000u + now.tv_nsec;
    int result = kill((pid_t)pid, !strcmp(argv[1], "hang") ? SIGSTOP : SIGKILL);
    int error = result ? errno : 0;
    printf("{\"action\":\"%s\",\"rc\":%d,\"errno\":%d,\"pid\":%ld,\"t_ns\":%" PRIu64 "}\n", argv[1],
           result, error, pid, time_ns);
    return result ? 1 : 0;
}
