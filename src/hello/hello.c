#include <stdio.h>
#include <unistd.h>
#include <sys/utsname.h>
#include <sched.h>

int main(void) {
    struct utsname u;
    if (uname(&u) == 0) {
        printf("uname: %s %s %s %s %s\n",
               u.sysname, u.nodename, u.release, u.version, u.machine);
    }

    int policy = sched_getscheduler(0);
    struct sched_param p = {0};
    sched_getparam(0, &p);
    const char *pname =
        policy == SCHED_FIFO   ? "FIFO"   :
        policy == SCHED_RR     ? "RR"     :
        policy == SCHED_OTHER  ? "OTHER"  :
#ifdef SCHED_SPORADIC
        policy == SCHED_SPORADIC ? "SPORADIC" :
#endif
        "?";
    printf("pid=%d  sched=%s  priority=%d\n", (int)getpid(), pname, p.sched_priority);
    return 0;
}
