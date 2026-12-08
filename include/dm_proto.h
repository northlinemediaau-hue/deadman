/* Wire format shared by deadmand and its clients, and the text status.
 * Portable C11: no operating system headers, so it is tested on the host.
 */
#ifndef DM_PROTO_H
#define DM_PROTO_H

#include <stddef.h>
#include <stdint.h>

#include "dm_supervisor.h"

#define DM_REG_REQUIRED 0x1u /* flag: the program is required */

/* Payload of the register command. */
typedef struct {
    char name[DM_NAME_MAX];
    uint32_t interval_ms;
    uint32_t flags;
} deadman_register_t;

/* Payload returned by the state command. failure is a dm_failure value. */
typedef struct {
    uint32_t failure;
    char culprit[DM_NAME_MAX];
} deadman_state_t;

/* Validates a register message received from another process. Never trusts
 * that the name is terminated. Copies the name to name_out. Returns DM_OK or
 * DM_E_INVALID. */
int dm_proto_check_register(const deadman_register_t *m,
                            char name_out[DM_NAME_MAX]);

/* For a message that carries a payload: 1 if the header and the whole payload
 * were really received. nbytes is the length the sender claims, received the
 * number of bytes that arrived in all (header included), need the smallest
 * payload that is valid. */
int dm_proto_payload_ok(uint64_t nbytes, uint64_t received, uint64_t header,
                        uint64_t need);

/* Reads a whole string as a number in base 8 or 10. Digits only: no sign, no
 * spaces, no trailing text, empty string refused. Values above max are refused
 * (max must fit in 32 bits). 0 on success, -1 on error; *out is then unchanged. */
int dm_parse_u32(const char *s, unsigned base, uint32_t max, uint32_t *out);

/* 1 if the tick is not 0 and the timeout is at least 4 times the tick (the
 * arithmetic is 64 bit, so a huge tick cannot wrap the product). */
int dm_timing_ok(uint32_t timeout_ms, uint32_t tick_ms);

/* errno style value (0 = success) for a supervisor result. */
int dm_result_errno(dm_result r);

const char *dm_failure_text(dm_failure f);

/* Text for "cat /dev/deadman". Writes at most size-1 bytes plus a NUL and
 * returns the number of bytes written (not counting the NUL). Does not change
 * the supervisor; call dm_check first so overdue programs are latched. */
size_t dm_status_format(const dm_supervisor *s, uint64_t now_ms, char *buf,
                        size_t size);

#endif
