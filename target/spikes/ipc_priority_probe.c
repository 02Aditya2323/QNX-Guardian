#define _QNX_SOURCE
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <unistd.h>

enum { TRIALS = 20, REQUESTS = 3, SERVER_BASE = 40 };
static const int clients[REQUESTS] = {20, 60, 20};

static void fail(const char *step) {
    perror(step);
    exit(EXIT_FAILURE);
}

static void thread_check(int rc, const char *step) {
    if (rc != 0) {
        fprintf(stderr, "%s: %s\n", step, strerror(rc));
        exit(EXIT_FAILURE);
    }
}

static void set_priority(int priority) {
    const struct sched_param param = {.sched_priority = priority};
    thread_check(pthread_setschedparam(pthread_self(), SCHED_RR, &param),
                 "pthread_setschedparam");
}

static int effective_priority(void) {
    struct sched_param param;
    int policy;
    thread_check(pthread_getschedparam(pthread_self(), &policy, &param),
                 "pthread_getschedparam");
    return param.sched_curpriority;
}

static void *send_requests(void *arg) {
    int coid = *(int *)arg;
    for (int i = 0; i < REQUESTS; ++i) {
        set_priority(clients[i]);
        int current = effective_priority();
        if (MsgSend(coid, &current, sizeof current, NULL, 0) != 0)
            fail("MsgSend");
    }
    return NULL;
}

static void run_trials(unsigned flags, const char *mode) {
    int chid = ChannelCreate(_NTO_CHF_PRIVATE | flags);
    if (chid == -1)
        fail("ChannelCreate");
    int coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1)
        fail("ConnectAttach");

    for (int trial = 1; trial <= TRIALS; ++trial) {
        set_priority(SERVER_BASE);
        int idle = effective_priority();
        pthread_t sender;
        thread_check(pthread_create(&sender, NULL, send_requests, &coid),
                     "pthread_create");
        for (int i = 0; i < REQUESTS; ++i) {
            int sent;
            int rcvid = MsgReceive(chid, &sent, sizeof sent, NULL);
            if (rcvid <= 0)
                fail("MsgReceive");
            int handling = effective_priority();
            if (MsgReply(rcvid, 0, NULL, 0) == -1)
                fail("MsgReply");
            printf("%s,%d,%d,%d,%d,%d,%d\n", mode, trial, i + 1, idle,
                   sent, handling, effective_priority());
        }
        thread_check(pthread_join(sender, NULL), "pthread_join");
    }
    if (ConnectDetach(coid) == -1)
        fail("ConnectDetach");
    if (ChannelDestroy(chid) == -1)
        fail("ChannelDestroy");
}

int main(void) {
    alarm(10);
    puts("channel,trial,request,idle,client,handling,after_reply");
    run_trials(0, "inheriting");
    run_trials(_NTO_CHF_FIXED_PRIORITY, "fixed");
    return EXIT_SUCCESS;
}
