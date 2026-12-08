#include "dm_proto.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifndef ECANCELED
#define ECANCELED 125
#endif

int dm_proto_check_register(const deadman_register_t *m,
                            char name_out[DM_NAME_MAX])
{
    size_t n = 0;

    if (m == NULL) {
        return DM_E_INVALID;
    }
    while (n < DM_NAME_MAX && m->name[n] != '\0') {
        n++;
    }
    if (n == 0 || n >= DM_NAME_MAX) {
        return DM_E_INVALID; /* empty, or not terminated inside the field */
    }
    if (m->interval_ms == 0 || m->interval_ms > DM_INTERVAL_MAX ||
        (m->flags & ~DM_REG_REQUIRED) != 0) {
        return DM_E_INVALID;
    }
    memcpy(name_out, m->name, n + 1);
    return DM_OK;
}

int dm_proto_payload_ok(uint64_t nbytes, uint64_t received, uint64_t header,
                        uint64_t need)
{
    if (received < header || nbytes < need) {
        return 0;
    }
    return nbytes <= received - header;
}

int dm_timing_ok(uint32_t timeout_ms, uint32_t tick_ms)
{
    return tick_ms != 0 && (uint64_t)timeout_ms >= 4u * (uint64_t)tick_ms;
}

int dm_parse_u32(const char *s, unsigned base, uint32_t max, uint32_t *out)
{
    uint64_t v = 0;

    if (s == NULL || out == NULL || (base != 8 && base != 10) || s[0] == '\0') {
        return -1;
    }
    for (; *s != '\0'; s++) {
        if (*s < '0' || *s >= '0' + (int)base) {
            return -1; /* sign, space, letter or digit outside the base */
        }
        v = v * base + (uint64_t)(*s - '0');
        if (v > max) {
            return -1; /* also stops the sum before it can wrap */
        }
    }
    *out = (uint32_t)v;
    return 0;
}

int dm_result_errno(dm_result r)
{
    switch (r) {
    case DM_OK:
        return 0;
    case DM_E_UNKNOWN:
        return ENOENT;
    case DM_E_DUPLICATE:
        return EEXIST;
    case DM_E_FULL:
        return ENOSPC;
    case DM_E_INVALID:
        return EINVAL;
    case DM_E_FAILED:
        return ECANCELED;
    case DM_E_REQUIRED:
        return EBUSY;
    }
    return EINVAL;
}

const char *dm_failure_text(dm_failure f)
{
    switch (f) {
    case DM_FAIL_NONE:
        return "none";
    case DM_FAIL_MISSED:
        return "missed its deadline";
    case DM_FAIL_DIED:
        return "died without saying goodbye";
    case DM_FAIL_ABSENT:
        return "required program never registered";
    }
    return "unknown";
}
