/* Public interface of /dev/deadman (QNX 8.0).
 *
 * Programs open /dev/deadman, register a name and an interval, then call
 * deadman_beat() before the interval runs out. If the program stops beating,
 * or its file descriptor closes without deadman_goodbye(), deadmand stops
 * feeding the hardware watchdog.
 *
 * Library functions return 0 on success or a positive errno value (the same
 * convention as devctl()). deadman_open() returns a file descriptor, or -1
 * with errno set.
 */
#ifndef DEADMAN_H
#define DEADMAN_H

#include <devctl.h>

#include "dm_proto.h"

#define DEADMAN_PATH "/dev/deadman"

/* The class and command numbers are ours; _DCMD_MISC is shared with other
 * drivers, so the numbers start high. */
#define DCMD_DEADMAN_REGISTER __DIOT(_DCMD_MISC, 0x5d01, deadman_register_t)
#define DCMD_DEADMAN_BEAT __DION(_DCMD_MISC, 0x5d02)
#define DCMD_DEADMAN_GOODBYE __DION(_DCMD_MISC, 0x5d03)
#define DCMD_DEADMAN_STATE __DIOF(_DCMD_MISC, 0x5d04, deadman_state_t)

int deadman_open(void);
int deadman_open_path(const char *path);
/* required != 0: the supervisor treats the program as required. */
int deadman_register(int fd, const char *name, unsigned interval_ms,
                     int required);
int deadman_beat(int fd);
int deadman_goodbye(int fd);
int deadman_state(int fd, deadman_state_t *out);
/* Closing without deadman_goodbye() counts as a failure. */
int deadman_close(int fd);

#endif
