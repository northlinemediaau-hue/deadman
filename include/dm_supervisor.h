/* deadman: decides whether the hardware watchdog may be fed.
 *
 * Pure C11, no operating system calls. Time is a monotonic millisecond count
 * supplied by the caller. A failure latches: once any client has failed, the
 * answer stays "starve" until the machine resets.
 */
#ifndef DM_SUPERVISOR_H
#define DM_SUPERVISOR_H

#include <stddef.h>
#include <stdint.h>

#define DM_NAME_MAX 32      /* including the terminating NUL */
#define DM_CLIENTS_MAX 32
#define DM_REQUIRED_MAX 16
#define DM_NO_DEADLINE UINT64_MAX
#define DM_INTERVAL_MAX 3600000u /* one hour; longer intervals are refused */

typedef enum {
    DM_OK = 0,
    DM_E_UNKNOWN,   /* no client of that name */
    DM_E_DUPLICATE, /* name already registered */
    DM_E_FULL,      /* table full */
    DM_E_INVALID,   /* bad name, or interval of 0 or above DM_INTERVAL_MAX */
    DM_E_FAILED,    /* the supervisor has already latched a failure */
    DM_E_REQUIRED   /* a required client may not unregister */
} dm_result;

typedef enum {
    DM_FAIL_NONE = 0,
    DM_FAIL_MISSED, /* a client did not check in before its deadline */
    DM_FAIL_DIED,   /* a client's connection closed without a goodbye */
    DM_FAIL_ABSENT  /* a required client never registered */
} dm_failure;

typedef struct {
    int used;
    char name[DM_NAME_MAX];
    uint64_t interval_ms;
    uint64_t deadline_ms;
} dm_client;

typedef struct {
    uint64_t start_ms;
    uint64_t grace_ms; /* required clients must register within this time */
    dm_client clients[DM_CLIENTS_MAX];
    char required[DM_REQUIRED_MAX][DM_NAME_MAX];
    size_t required_count;
    dm_failure failure;
    char culprit[DM_NAME_MAX];
} dm_supervisor;

void dm_init(dm_supervisor *s, uint64_t now_ms, uint64_t grace_ms);
dm_result dm_require(dm_supervisor *s, const char *name);
dm_result dm_register(dm_supervisor *s, const char *name, uint64_t interval_ms,
                      uint64_t now_ms);
dm_result dm_beat(dm_supervisor *s, const char *name, uint64_t now_ms);
dm_result dm_unregister(dm_supervisor *s, const char *name, uint64_t now_ms);
dm_result dm_client_died(dm_supervisor *s, const char *name, uint64_t now_ms);

/* Returns DM_FAIL_NONE while the watchdog may be fed. */
dm_failure dm_check(dm_supervisor *s, uint64_t now_ms);

/* Latest time at which every current obligation is still met. Checking one
 * millisecond later finds the failure. DM_NO_DEADLINE if nothing is pending. */
uint64_t dm_next_deadline(const dm_supervisor *s);

#endif
