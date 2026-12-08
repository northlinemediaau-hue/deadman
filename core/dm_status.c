#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "dm_proto.h"

typedef struct {
    char *buf;
    size_t size, len;
} out;

static void put(out *o, const char *fmt, ...)
{
    va_list ap;
    int n;

    if (o->len + 1 >= o->size) {
        return;
    }
    va_start(ap, fmt);
    n = vsnprintf(o->buf + o->len, o->size - o->len, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if ((size_t)n >= o->size - o->len) {
        o->len = o->size - 1; /* truncated */
    } else {
        o->len += (size_t)n;
    }
}

static int registered(const dm_supervisor *s, const char *name)
{
    for (size_t i = 0; i < DM_CLIENTS_MAX; i++) {
        if (s->clients[i].used && strcmp(s->clients[i].name, name) == 0) {
            return 1;
        }
    }
    return 0;
}

size_t dm_status_format(const dm_supervisor *s, uint64_t now_ms, char *buf,
                        size_t size)
{
    out o = {buf, size, 0};

    if (buf == NULL || size == 0) {
        return 0;
    }
    buf[0] = '\0';
    if (s->failure == DM_FAIL_NONE) {
        put(&o, "deadman: OK, feeding the watchdog\n");
    } else {
        put(&o, "deadman: STARVING, '%s' %s\n", s->culprit,
            dm_failure_text(s->failure));
    }
    put(&o, "%-*s %12s %14s  %s\n", DM_NAME_MAX - 1, "program", "interval_ms",
        "since_beat_ms", "state");
    for (size_t i = 0; i < DM_CLIENTS_MAX; i++) {
        const dm_client *c = &s->clients[i];
        if (!c->used) {
            continue;
        }
        uint64_t last = c->deadline_ms - c->interval_ms;
        uint64_t since = now_ms > last ? now_ms - last : 0;
        const char *state = "ok";
        if (s->failure != DM_FAIL_NONE && strcmp(s->culprit, c->name) == 0) {
            state = s->failure == DM_FAIL_DIED ? "DIED" : "FAILED";
        } else if (now_ms > c->deadline_ms) {
            state = "OVERDUE";
        }
        put(&o, "%-*s %12" PRIu64 " %14" PRIu64 "  %s\n", DM_NAME_MAX - 1,
            c->name, c->interval_ms, since, state);
    }
    for (size_t i = 0; i < s->required_count; i++) {
        if (!registered(s, s->required[i])) {
            put(&o, "%-*s %12s %14s  %s\n", DM_NAME_MAX - 1, s->required[i],
                "-", "-",
                (s->failure == DM_FAIL_ABSENT &&
                 strcmp(s->culprit, s->required[i]) == 0)
                    ? "ABSENT"
                    : "required, not yet registered");
        }
    }
    return o.len;
}
