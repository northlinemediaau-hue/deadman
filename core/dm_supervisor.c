#include "dm_supervisor.h"

#include <string.h>

static int name_ok(const char *name)
{
    return name != NULL && name[0] != '\0' && strlen(name) < DM_NAME_MAX;
}

static dm_client *find(dm_supervisor *s, const char *name)
{
    for (size_t i = 0; i < DM_CLIENTS_MAX; i++) {
        if (s->clients[i].used && strcmp(s->clients[i].name, name) == 0) {
            return &s->clients[i];
        }
    }
    return NULL;
}

static int is_registered(const dm_supervisor *s, const char *name)
{
    for (size_t i = 0; i < DM_CLIENTS_MAX; i++) {
        if (s->clients[i].used && strcmp(s->clients[i].name, name) == 0) {
            return 1;
        }
    }
    return 0;
}

static int is_required(const dm_supervisor *s, const char *name)
{
    for (size_t i = 0; i < s->required_count; i++) {
        if (strcmp(s->required[i], name) == 0) {
            return 1;
        }
    }
    return 0;
}

static void latch(dm_supervisor *s, dm_failure failure, const char *name)
{
    if (s->failure != DM_FAIL_NONE) {
        return; /* the first failure is the one reported */
    }
    s->failure = failure;
    strncpy(s->culprit, name, DM_NAME_MAX - 1);
    s->culprit[DM_NAME_MAX - 1] = '\0';
}

/* Applies everything that has become overdue by now_ms. Every operation calls
 * this first, so the outcome does not depend on how often the timer ran. When
 * several things are overdue, the one that was due first is blamed; clients due
 * in the same millisecond are settled by name, not by table slot. */
static void evaluate(dm_supervisor *s, uint64_t now_ms)
{
    const char *worst = NULL;
    dm_failure kind = DM_FAIL_NONE;
    uint64_t worst_due = DM_NO_DEADLINE;

    if (s->failure != DM_FAIL_NONE) {
        return;
    }
    for (size_t i = 0; i < DM_CLIENTS_MAX; i++) {
        const dm_client *c = &s->clients[i];
        if (!c->used || now_ms <= c->deadline_ms) {
            continue;
        }
        if (worst == NULL || c->deadline_ms < worst_due ||
            (c->deadline_ms == worst_due && strcmp(c->name, worst) < 0)) {
            worst = c->name;
            worst_due = c->deadline_ms;
            kind = DM_FAIL_MISSED;
        }
    }
    uint64_t grace_end = s->start_ms + s->grace_ms;
    if (now_ms > grace_end && grace_end < worst_due) {
        for (size_t i = 0; i < s->required_count; i++) {
            if (!is_registered(s, s->required[i])) {
                worst = s->required[i];
                worst_due = grace_end;
                kind = DM_FAIL_ABSENT;
                break;
            }
        }
    }
    if (worst != NULL) {
        latch(s, kind, worst);
    }
}

void dm_init(dm_supervisor *s, uint64_t now_ms, uint64_t grace_ms)
{
    memset(s, 0, sizeof(*s));
    s->start_ms = now_ms;
    s->grace_ms = grace_ms;
}

dm_result dm_require(dm_supervisor *s, const char *name)
{
    if (!name_ok(name)) {
        return DM_E_INVALID;
    }
    if (is_required(s, name)) {
        return DM_E_DUPLICATE;
    }
    if (s->required_count == DM_REQUIRED_MAX) {
        return DM_E_FULL;
    }
    strcpy(s->required[s->required_count++], name);
    return DM_OK;
}

dm_result dm_register(dm_supervisor *s, const char *name, uint64_t interval_ms,
                      uint64_t now_ms)
{
    evaluate(s, now_ms);
    if (s->failure != DM_FAIL_NONE) {
        return DM_E_FAILED;
    }
    if (!name_ok(name) || interval_ms == 0 || interval_ms > DM_INTERVAL_MAX) {
        return DM_E_INVALID;
    }
    if (find(s, name) != NULL) {
        return DM_E_DUPLICATE;
    }
    for (size_t i = 0; i < DM_CLIENTS_MAX; i++) {
        dm_client *c = &s->clients[i];
        if (!c->used) {
            c->used = 1;
            strcpy(c->name, name);
            c->interval_ms = interval_ms;
            c->deadline_ms = now_ms + interval_ms;
            return DM_OK;
        }
    }
    return DM_E_FULL;
}

/* Common entry for operations on an existing client. */
static dm_result lookup(dm_supervisor *s, const char *name, uint64_t now_ms,
                        dm_client **out)
{
    evaluate(s, now_ms);
    if (s->failure != DM_FAIL_NONE) {
        return DM_E_FAILED;
    }
    if (!name_ok(name)) {
        return DM_E_INVALID;
    }
    *out = find(s, name);
    return *out != NULL ? DM_OK : DM_E_UNKNOWN;
}

dm_result dm_beat(dm_supervisor *s, const char *name, uint64_t now_ms)
{
    dm_client *c = NULL;
    dm_result r = lookup(s, name, now_ms, &c);
    if (r == DM_OK) {
        c->deadline_ms = now_ms + c->interval_ms;
    }
    return r;
}

dm_result dm_unregister(dm_supervisor *s, const char *name, uint64_t now_ms)
{
    dm_client *c = NULL;
    dm_result r = lookup(s, name, now_ms, &c);
    if (r != DM_OK) {
        return r;
    }
    if (is_required(s, name)) {
        return DM_E_REQUIRED;
    }
    c->used = 0;
    return DM_OK;
}

dm_result dm_client_died(dm_supervisor *s, const char *name, uint64_t now_ms)
{
    dm_client *c = NULL;
    dm_result r = lookup(s, name, now_ms, &c);
    if (r == DM_OK) {
        latch(s, DM_FAIL_DIED, name);
    }
    return r;
}

dm_failure dm_check(dm_supervisor *s, uint64_t now_ms)
{
    evaluate(s, now_ms);
    return s->failure;
}

uint64_t dm_next_deadline(const dm_supervisor *s)
{
    uint64_t next = DM_NO_DEADLINE;

    if (s->failure != DM_FAIL_NONE) {
        return DM_NO_DEADLINE;
    }
    for (size_t i = 0; i < DM_CLIENTS_MAX; i++) {
        const dm_client *c = &s->clients[i];
        if (c->used && c->deadline_ms < next) {
            next = c->deadline_ms;
        }
    }
    uint64_t grace_end = s->start_ms + s->grace_ms;
    if (grace_end < next) {
        for (size_t i = 0; i < s->required_count; i++) {
            if (!is_registered(s, s->required[i])) {
                next = grace_end;
                break;
            }
        }
    }
    return next;
}
