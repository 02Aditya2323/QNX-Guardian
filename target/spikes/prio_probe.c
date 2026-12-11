#define _QNX_SOURCE
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <unistd.h>
int main(void) {
  int points[] = {1, 10, 61, 62, 63, 64, 65, 70, 71, 85, 86,
                  90, 91, 100, 200, 201, 253, 254, 255};
  printf("uid=%u gid=%u sched_max=%d\n", (unsigned)getuid(), (unsigned)getgid(),
         sched_get_priority_max(SCHED_RR));
  for (unsigned i = 0; i < sizeof points / sizeof points[0]; i++) {
    struct sched_param q = {.sched_priority = points[i]}, got;
    int pol;
    int rc = pthread_setschedparam(pthread_self(), SCHED_RR, &q);
    int grc = pthread_getschedparam(pthread_self(), &pol, &got);
    printf("requested=%d rc=%d get_rc=%d achieved=%d policy=%d\n", points[i],
           rc, grc, got.sched_priority, pol);
  }
  return 0;
}
