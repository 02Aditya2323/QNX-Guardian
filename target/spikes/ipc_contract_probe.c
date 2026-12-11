/* Benign IPC contract test for the idle Guardian simulator guest. */
#define _QNX_SOURCE
#include "gdn_runtime.h"
#include <signal.h>

enum { SAMPLE = 37 };
static const char object[] = "/gdn_ipc_contract_probe";

static int relay(const char *name, int next) {
    name_attach_t *service = name_attach(NULL, name, 0);
    if (!service)
        return 1;
    printf("%s ready pid=%d\n", name, getpid());
    int sender_scoid = -1;
    for (;;) {
        union {
            int sample;
            gdn_hdr_t header;
            struct _pulse pulse;
        } message = {0};
        struct _msg_info info;
        int id = MsgReceive(service->chid, &message, sizeof message, &info);
        if (id < 0)
            return 1;
        if (!id) {
            if (message.pulse.code == _PULSE_CODE_DISCONNECT) {
                ConnectDetach(message.pulse.scoid);
                if (message.pulse.scoid == sender_scoid) {
                    printf("%s disconnect\n", name);
                    return 0;
                }
            }
            continue;
        }
        if (message.header.type == _IO_CONNECT && info.srcmsglen > (ssize_t)sizeof(int)) {
            MsgReply(id, EOK, NULL, 0);
            continue;
        }
        if (info.srcmsglen != sizeof(int) || message.sample != SAMPLE) {
            MsgError(id, EBADMSG);
            return 1;
        }
        sender_scoid = info.scoid;
        int reply = message.sample;
        if (next >= 0 && gdn_send(next, &message.sample, sizeof message.sample,
                                  &reply, sizeof reply) == -1) {
            perror("relay MsgSend");
            MsgError(id, EIO);
            return 1;
        }
        printf("%s sender=%d reply=%d\n", name, info.pid, reply);
        if (MsgReply(id, EOK, &reply, sizeof reply) == -1)
            return 1;
    }
}

static int owner(void) {
    int *value = gdn_shm(object, sizeof *value, 1);
    if (!value)
        return 1;
    *value = SAMPLE;
    int downstream = name_open(GDN_NAME_CTL, 0);
    if (downstream < 0)
        return 1;
    int rc = relay(GDN_NAME_SUP, downstream);
    name_close(downstream);
    shm_unlink(object);
    return rc;
}

static int client(void) {
    int coid = name_open(GDN_NAME_SUP, 0), value = SAMPLE, reply = 0;
    if (coid < 0 || gdn_send(coid, &value, sizeof value, &reply, sizeof reply) == -1 ||
        reply != SAMPLE)
        return 1;
    printf("client pid=%d reply=%d\n", getpid(), reply);
    return name_close(coid) == -1;
}

static int access_probe(int may_read) {
    int fd = shm_open(object, O_RDONLY, 0);
    int read_errno = fd == -1 ? errno : 0;
    if (fd >= 0)
        close(fd);
    int wr = shm_open(object, O_RDWR, 0);
    int write_errno = wr == -1 ? errno : 0;
    if (wr >= 0)
        close(wr);
    printf("uid=%d read_errno=%d write_errno=%d\n", (int)getuid(), read_errno, write_errno);
    return read_errno != (may_read ? 0 : EACCES) || write_errno != EACCES;
}

static int restricted_connect(void) {
    int connection = name_open(GDN_NAME_CTL, 0);
    int connect_error = connection < 0 ? errno : 0;
    if (connection >= 0)
        name_close(connection);
    printf("uid=%d controller_connect_errno=%d\n", (int)getuid(), connect_error);
    return connect_error != EACCES && connect_error != EPERM;
}

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    alarm(12);
    if (!strcmp(argv[1], "sink"))
        return relay(GDN_NAME_CTL, -1);
    if (!strcmp(argv[1], "owner"))
        return owner();
    if (!strcmp(argv[1], "client"))
        return client();
    if (!strcmp(argv[1], "member"))
        return access_probe(1);
    if (!strcmp(argv[1], "other"))
        return access_probe(0);
    if (!strcmp(argv[1], "restricted-connect"))
        return restricted_connect();
    if (!strcmp(argv[1], "pulse")) {
        struct _pulse pulse;
        int timer = gdn_timer(100, 20);
        if (timer < 0 || MsgReceivePulse(timer, &pulse, sizeof pulse, NULL) < 0)
            return 1;
        printf("timer pulse=%d\n", pulse.code);
        return pulse.code != GDN_PULSE_TICK;
    }
    return 2;
}
