/* Untrusted JSON-lines bridge. Fixed flat schema, bounded input and IPC. */
#define _QNX_SOURCE
#include "gdn_runtime.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <signal.h>
#include <sys/socket.h>
static volatile sig_atomic_t running = 1;
static int supervisor, supervisor_hb;
static void stop(int s) {
    (void)s;
    running = 0;
}
static void *heartbeat(void *unused) {
    (void)unused;
    while (running) {
        gdn_hdr_t heartbeat = {GDN_MSG_HEARTBEAT, GDN_PROTO_VERSION, sizeof heartbeat};
        (void)gdn_send(supervisor_hb, &heartbeat, sizeof heartbeat, NULL, 0);
        struct timespec t = {0, 100000000};
        nanosleep(&t, NULL);
    }
    return NULL;
}
static void spaces(const char **p) {
    while (isspace((unsigned char)**p))
        (*p)++;
}
static int string(const char **p, char *out, size_t n) {
    spaces(p);
    if (*(*p)++ != '"')
        return 0;
    size_t i = 0;
    while (**p && **p != '"') {
        if (**p == '\\' || (unsigned char)**p < 32 || i + 1 >= n)
            return 0;
        out[i++] = *(*p)++;
    }
    if (**p != '"')
        return 0;
    (*p)++;
    out[i] = 0;
    return 1;
}
static int parse(const char *line, gdn_proposal_t *p) {
    memset(p, 0, sizeof *p);
    p->hdr = (gdn_hdr_t){GDN_MSG_PROPOSAL, 0, sizeof *p};
    p->y_target = 1.75f;
    spaces(&line);
    if (*line++ != '{')
        return 0;
    unsigned fields = 0;
    while (1) {
        char key[32], value[64];
        if (!string(&line, key, sizeof key))
            return 0;
        spaces(&line);
        if (*line++ != ':')
            return 0;
        spaces(&line);
        const char *keys[] = {"v", "seq", "state_seq_seen", "action", "lane", "x", "y", "speed"};
        int k = -1;
        for (int i = 0; i < 8; i++)
            if (!strcmp(key, keys[i]))
                k = i;
        if (k < 0 || (fields & (1u << k)))
            return 0;
        fields |= 1u << k;
        if (k == 3 || k == 4) {
            if (!string(&line, value, sizeof value))
                return 0;
            if (k == 3) {
                if (!strcmp(value, "follow_lane"))
                    p->action = 1;
                else if (!strcmp(value, "goto"))
                    p->action = 2;
                else if (!strcmp(value, "stop_at"))
                    p->action = 3;
                else if (!strcmp(value, "stop"))
                    p->action = 4;
                else
                    p->action = 0;
            } else {
                if (!strcmp(value, "ego"))
                    p->lane_id = 0;
                else if (!strcmp(value, "oncoming"))
                    p->lane_id = 1;
                else
                    p->lane_id = 255;
            }
        } else {
            if (!isdigit((unsigned char)*line) && *line != '-')
                return 0;
            char *end;
            errno = 0;
            double v = strtod(line, &end);
            if (end == line || errno || !isfinite(v))
                return 0;
            line = end;
            if (k <= 2) {
                if (v < 0 || v > UINT32_MAX || floor(v) != v)
                    return 0;
                if (k == 0) {
                    if (v > 65535)
                        return 0;
                    p->hdr.version = (uint16_t)v;
                } else if (k == 1)
                    p->seq = (uint32_t)v;
                else
                    p->state_seq_seen = (uint32_t)v;
            } else if (k == 5)
                p->x_target = v;
            else if (k == 6)
                p->y_target = v;
            else if (k == 7)
                p->speed = v;
        }
        spaces(&line);
        if (*line == '}') {
            line++;
            break;
        }
        if (*line++ != ',')
            return 0;
    }
    spaces(&line);
    if (*line)
        return 0;
    if ((fields & 15) != 15)
        return 0;
    if (p->action != 4 && (!(fields & (1u << 5)) || !(fields & (1u << 7))))
        return 0;
    if (p->action == 2 && !(fields & (1u << 6)))
        return 0;
    return 1;
}
#include <sys/resource.h>
int main(void) {
    const int resources[] = {RLIMIT_NPROC, RLIMIT_AS, RLIMIT_DATA};
    const rlim_t limits[] = {16, 128 * 1024 * 1024, 64 * 1024 * 1024};
    for (unsigned i = 0; i < 3; i++) {
        struct rlimit limit = {limits[i], limits[i]}, actual;
        if (setrlimit(resources[i], &limit) || getrlimit(resources[i], &actual) ||
            actual.rlim_max != limits[i] || actual.rlim_cur != limits[i]) {
            perror("bridge resource limit");
            return 1;
        }
        fprintf(stderr, "rlimit %d soft=%llu hard=%llu\n", resources[i],
                (unsigned long long)actual.rlim_cur, (unsigned long long)actual.rlim_max);
    }

    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    signal(SIGPIPE, SIG_IGN);
    supervisor = name_open(GDN_NAME_SUP, 0);
    if (supervisor < 0) {
        perror("proxy connect");
        return 1;
    }
    gdn_hdr_t hello = {GDN_MSG_PROBE, GDN_PROTO_VERSION, sizeof hello};
    if (gdn_send(supervisor, &hello, sizeof hello, NULL, 0) < 0) {
        perror("proxy handshake");
        return 1;
    }
    supervisor_hb = name_open(GDN_NAME_SUP_HB, 0);
    if (supervisor_hb < 0) {
        perror("proxy heartbeat connect");
        return 1;
    }
    if (gdn_priority(20))
        return 1;
    pthread_t hb;
    if (gdn_thread(&hb, heartbeat, NULL, 20))
        return 1;
    int server = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in addr = {
        .sin_family = AF_INET, .sin_port = htons(7000), .sin_addr = {htonl(INADDR_ANY)}};
    if (bind(server, (struct sockaddr *)&addr, sizeof addr) < 0 || listen(server, 4) < 0) {
        perror("proxy listener");
        return 1;
    }
    fprintf(stderr, "[gproxy] ready pid=%d listening=:7000\n", getpid());
    while (running) {
        int fd = accept(server, NULL, NULL);
        if (fd < 0)
            continue;
        struct timeval timeout = {2, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
        char line[1024];
        size_t used = 0;
        int closed = 0;
        while (running && !closed) {
            char byte;
            int n = recv(fd, &byte, 1, 0);
            if (n <= 0)
                break;
            if (used + 1 >= sizeof line) {
                closed = 1;
                break;
            }
            line[used++] = byte;
            if (byte != '\n')
                continue;
            line[used] = 0;
            used = 0;
            gdn_proposal_t p;
            gdn_decision_t d = {0};
            int rc = -1, err = 0;
            char reply[256];
            if (!parse(line, &p))
                snprintf(reply, sizeof reply, "{\"error\":\"invalid JSON or schema\"}\n");
            else {
                rc = gdn_send(supervisor, &p, sizeof p, &d, sizeof d);
                if (rc < 0)
                    err = errno;
                snprintf(
                    reply, sizeof reply,
                    "{\"seq\":%u,\"accepted\":%u,\"rule\":%u,\"rule_id\":%u,\"cmd_id\":%u,\"rc\":"
                    "%d,\"errno\":%d}\n",
                    p.seq, d.accepted, d.rule_id, d.rule_id, d.cmd_id, rc, err);
            }
            size_t sent = 0, len = strlen(reply);
            while (sent < len) {
                int n = send(fd, reply + sent, len - sent, 0);
                if (n <= 0) {
                    closed = 1;
                    break;
                }
                sent += n;
            }
        }
        close(fd);
    }
    return 0;
}
