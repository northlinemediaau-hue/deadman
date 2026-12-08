/* Client library for /dev/deadman. QNX only (uses devctl). */
#include "deadman.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

int deadman_open_path(const char *path)
{
    /* close-on-exec: a program that execs another one must not leave the
     * descriptor open in it, or that program would hide a crash. A plain
     * fork() without exec still shares the descriptor (documented limit). */
    return open(path, O_RDWR | O_CLOEXEC);
}

int deadman_open(void)
{
    return deadman_open_path(DEADMAN_PATH);
}

int deadman_register(int fd, const char *name, unsigned interval_ms,
                     int required)
{
    deadman_register_t m;

    if (name == NULL || strlen(name) >= sizeof(m.name)) {
        return EINVAL;
    }
    memset(&m, 0, sizeof(m));
    strcpy(m.name, name);
    m.interval_ms = interval_ms;
    m.flags = required ? DM_REG_REQUIRED : 0;
    return devctl(fd, DCMD_DEADMAN_REGISTER, &m, sizeof(m), NULL);
}

int deadman_beat(int fd)
{
    return devctl(fd, DCMD_DEADMAN_BEAT, NULL, 0, NULL);
}

int deadman_goodbye(int fd)
{
    return devctl(fd, DCMD_DEADMAN_GOODBYE, NULL, 0, NULL);
}

int deadman_state(int fd, deadman_state_t *out)
{
    return devctl(fd, DCMD_DEADMAN_STATE, out, sizeof(*out), NULL);
}

int deadman_close(int fd)
{
    return close(fd) == 0 ? 0 : errno;
}
