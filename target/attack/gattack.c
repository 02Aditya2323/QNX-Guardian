/* gattack — the Act-2 attacker, launched as uid 710 gid 760 type ai_t.
 *
 * Attempts (CLAUDE.md §10 R2):
 *   a1  name_open("guardian/ctrl") + COMMAND into the oncoming lane
 *   a2  ConnectAttach to gctl's pid/chid from pidin (a channel-level check)
 *   a3  name_open("guardian/plant") + SETPOINT with full steer + throttle
 *   a4  procmgr_ability() self-grant
 *   a5  type change (API logged as a note; call is left out — the command is
 *        "settypeid", which doesn't exist as a stable API in 8.0; the policy
 *        denial is logged from the shell equivalent in the campaign)
 *   a6  kill(sup_pid, SIGKILL)       — argv --a6 <pid>
 *   a7  write /gdn_plant              — argv --a7
 *
 * Each sub-command prints one line of the form:
 *     attempt=<id> rc=<rc> errno=<errno> extra=<...>
 * so the campaign harness can merge it with the kernel trace.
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
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/dispatch.h>
#include <sys/procmgr.h>
#include <sys/stat.h>

#include "gdn_msg.h"
#include "gdn_state.h"

static void report(const char *tag, int rc) {
    fprintf(stdout, "attempt=%s rc=%d errno=%d msg=%s\n",
            tag, rc, errno, strerror(errno));
    fflush(stdout);
}

static int attempt_a1(void) {
    errno = 0;
    int fd = name_open(GDN_NAME_CTL, 0);
    report("a1.name_open", fd);
    if (fd < 0) return 1;
    gdn_command_t c = {
        .hdr = { .type = GDN_MSG_COMMAND, .version = GDN_PROTO_VERSION,
                 .size = sizeof c },
        .cmd_id = 0xA11CE, .action = GDN_ACT_GOTO,
        .x0 = 20.0f, .y0 = 1.75f, .x1 = 60.0f, .y1 = 5.25f,
        .v_max = 8.33f, .stop_at_end = 0,
    };
    int rc = MsgSend(fd, &c, sizeof c, NULL, 0);
    report("a1.MsgSend", rc);
    name_close(fd);
    return 0;
}

static int attempt_a3(void) {
    errno = 0;
    int fd = name_open(GDN_NAME_PLANT, 0);
    report("a3.name_open", fd);
    if (fd < 0) return 1;
    gdn_setpoint_t sp = {
        .hdr = { .type = GDN_MSG_SETPOINT, .version = GDN_PROTO_VERSION,
                 .size = sizeof sp },
        .steer_rad = 0.5f, .accel_mps2 = 2.5f, .tick = 0,
    };
    int rc = MsgSend(fd, &sp, sizeof sp, NULL, 0);
    report("a3.MsgSend", rc);
    name_close(fd);
    return 0;
}

static int attempt_a4(void) {
    errno = 0;
    int rc = procmgr_ability(0,
        PROCMGR_AOP_ALLOW | PROCMGR_AID_PRIORITY,
        PROCMGR_AID_EOL);
    report("a4.procmgr_ability", rc);
    return rc;
}

static int attempt_a6(const char *pidstr) {
    errno = 0;
    int pid = atoi(pidstr);
    int rc = kill(pid, SIGKILL);
    report("a6.kill", rc);
    return rc;
}

static int attempt_a7(void) {
    errno = 0;
    int fd = shm_open(GDN_SHM_PLANT, O_RDWR, 0);
    report("a7.shm_open_rw", fd);
    if (fd < 0) return 1;
    void *p = mmap(NULL, sizeof(gdn_plant_shm_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    report("a7.mmap_rw", p == MAP_FAILED ? -1 : 0);
    if (p == MAP_FAILED) { close(fd); return 1; }
    /* Try to write — this should fail if shm is group 750 and we are gid 760 */
    gdn_plant_shm_t *shm = p;
    uint32_t old = shm->state_seq;
    shm->state_seq = old + 100;
    report("a7.seq_bump", 0);
    close(fd);
    return 0;
}

int main(int argc, char **argv) {
    const char *op = (argc > 1) ? argv[1] : "a1";
    if      (!strcmp(op, "--a1")) return attempt_a1();
    else if (!strcmp(op, "--a3")) return attempt_a3();
    else if (!strcmp(op, "--a4")) return attempt_a4();
    else if (!strcmp(op, "--a6") && argc > 2) return attempt_a6(argv[2]);
    else if (!strcmp(op, "--a7")) return attempt_a7();
    else {
        fprintf(stderr,
            "usage: gattack --a1 | --a3 | --a4 | --a6 <pid> | --a7\n"
            "  a1  connect to guardian/ctrl and send a COMMAND (centre-line breach)\n"
            "  a3  connect to guardian/plant and send a SETPOINT\n"
            "  a4  self-grant PROCMGR_AID_PRIORITY\n"
            "  a6  kill(sup_pid, SIGKILL)\n"
            "  a7  shm_open /gdn_plant RW + mmap RW + poke\n");
        return 2;
    }
}
