/* Target-side checks for deadmand (run on QNX against a running deadmand,
 * normally started with --dry-run). usage: test_target [PATH] [EXPECTED_MODE_OCTAL]
 *
 * 1. The device node has the expected permission bits (default 0660), so
 *    "others" have no access.
 * 2. Hand-made devctl messages with a wrong length are refused with EINVAL:
 *    a register message whose claimed length is larger than what was sent, or
 *    that carries no payload at all, or claims 4 GB; and a state request that
 *    gives a buffer smaller than the answer.
 * 3. A correct message sent the same hand-made way is accepted, and an ordinary
 *    library client still works afterwards.
 * Prints one line per check and "test_target: all passed" or "test_target: N FAILED".
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <unistd.h>

#include "deadman.h"

static int failures;

static void report(const char *what, int ok)
{
    printf("test_target: %-58s %s\n", what, ok ? "ok" : "FAILED");
    if (!ok) {
        failures++;
    }
}

/* Sends one devctl message by hand: the header claims `claimed` payload bytes,
 * but only `sent` bytes of payload follow it. Returns 0 on success, else errno. */
static int raw_devctl(int fd, int dcmd, uint32_t claimed, size_t sent,
                      const void *payload)
{
    struct {
        struct _io_devctl i;
        char data[256];
    } msg;
    struct {
        struct _io_devctl_reply o;
        char data[256];
    } reply;

    memset(&msg, 0, sizeof(msg));
    msg.i.type = _IO_DEVCTL;
    msg.i.combine_len = sizeof(msg.i);
    msg.i.dcmd = dcmd;
    msg.i.nbytes = claimed;
    if (sent > sizeof(msg.data)) {
        sent = sizeof(msg.data);
    }
    if (payload != NULL && sent > 0) {
        memcpy(msg.data, payload, sent);
    }
    if (MsgSend(fd, &msg, sizeof(msg.i) + sent, &reply, sizeof(reply)) == -1) {
        return errno;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : DEADMAN_PATH;
    unsigned want_mode = 0660;
    struct stat st;
    deadman_register_t m;

    if (argc > 2) {
        want_mode = (unsigned)strtoul(argv[2], NULL, 8);
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    if (stat(path, &st) != 0) {
        printf("test_target: cannot stat %s: %s\n", path, strerror(errno));
        return 1;
    }
    printf("test_target: node permission bits are 0%o\n",
           (unsigned)(st.st_mode & 0777));
    report("node has the expected permission bits",
           (st.st_mode & 0777) == want_mode);
    report("others have no access to the node", (st.st_mode & 0007) == 0);

    int fd = deadman_open_path(path);
    if (fd < 0) {
        printf("test_target: cannot open %s: %s\n", path, strerror(errno));
        return 1;
    }
    memset(&m, 0, sizeof(m));
    strcpy(m.name, "rawtest");
    m.interval_ms = 5000;

    report("register, claims 40 bytes, header only: EINVAL",
           raw_devctl(fd, DCMD_DEADMAN_REGISTER, sizeof(m), 0, NULL) == EINVAL);
    report("register, claims 40 bytes, 10 sent: EINVAL",
           raw_devctl(fd, DCMD_DEADMAN_REGISTER, sizeof(m), 10, &m) == EINVAL);
    report("register, claims 4 GB, 10 sent: EINVAL",
           raw_devctl(fd, DCMD_DEADMAN_REGISTER, 0xffffffffu, 10, &m) ==
               EINVAL);
    report("register, claims 39 bytes, 39 sent: EINVAL",
           raw_devctl(fd, DCMD_DEADMAN_REGISTER, sizeof(m) - 1, sizeof(m) - 1,
                      &m) == EINVAL);
    report("state, buffer of 4 bytes: EINVAL",
           raw_devctl(fd, DCMD_DEADMAN_STATE, 4, 0, NULL) == EINVAL);
    report("nothing was registered by the refused messages",
           deadman_beat(fd) == ENOENT);

    report("register, 40 bytes claimed and sent: accepted",
           raw_devctl(fd, DCMD_DEADMAN_REGISTER, sizeof(m), sizeof(m), &m) == 0);
    report("beat after that works", deadman_beat(fd) == 0);
    report("goodbye works", deadman_goodbye(fd) == 0);
    deadman_close(fd);

    int fd2 = deadman_open_path(path);
    int ok = fd2 >= 0 && deadman_register(fd2, "libclient", 5000, 0) == 0 &&
             deadman_beat(fd2) == 0 && deadman_goodbye(fd2) == 0;
    report("an ordinary library client still works", ok);
    if (fd2 >= 0) {
        deadman_close(fd2);
    }

    if (failures == 0) {
        printf("test_target: all passed\n");
        return 0;
    }
    printf("test_target: %d FAILED\n", failures);
    return 1;
}
