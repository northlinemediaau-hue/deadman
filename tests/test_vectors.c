/* Runs the files in tests/vectors against the C core.
 * usage: test_vectors file.dmv [file.dmv ...] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dm_supervisor.h"

static const char *const RESULTS[] = {"ok",   "unknown", "duplicate", "full",
                                      "invalid", "failed", "required"};
static const char *const FAILURES[] = {"none", "missed", "died", "absent"};

static int run(const char *path)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        printf("FAIL %s: cannot open\n", path);
        return 1;
    }
    static dm_supervisor sup;
    char required[DM_REQUIRED_MAX][64];
    int required_count = 0, started = 0, steps = 0, failed = 0, number = 0;
    unsigned long long grace = 0;
    char line[256];

    while (fgets(line, sizeof(line), f) != NULL) {
        char w[5][64] = {{0}};
        number++;
        int n = sscanf(line, "%63s %63s %63s %63s %63s", w[0], w[1], w[2], w[3],
                       w[4]);
        if (n < 1 || w[0][0] == '#') {
            continue;
        }
        if (strcmp(w[0], "grace") == 0) {
            grace = strtoull(w[1], NULL, 10);
            continue;
        }
        if (strcmp(w[0], "require") == 0 && required_count < DM_REQUIRED_MAX) {
            strcpy(required[required_count++], w[1]);
            continue;
        }
        if (!started) {
            dm_init(&sup, 0, grace);
            for (int i = 0; i < required_count; i++) {
                dm_require(&sup, required[i]);
            }
            started = 1;
        }
        unsigned long long now = strtoull(w[0], NULL, 10);
        const char *op = w[1];
        char got[160], want[160];

        if (strcmp(op, "register") == 0) {
            dm_result r = dm_register(&sup, w[2], strtoull(w[3], NULL, 10), now);
            snprintf(got, sizeof(got), "%s", RESULTS[r]);
            snprintf(want, sizeof(want), "%s", w[4]);
        } else if (strcmp(op, "beat") == 0 || strcmp(op, "unregister") == 0 ||
                   strcmp(op, "died") == 0) {
            dm_result r = op[0] == 'b'   ? dm_beat(&sup, w[2], now)
                          : op[0] == 'u' ? dm_unregister(&sup, w[2], now)
                                         : dm_client_died(&sup, w[2], now);
            snprintf(got, sizeof(got), "%s", RESULTS[r]);
            snprintf(want, sizeof(want), "%s", w[3]);
        } else if (strcmp(op, "check") == 0) {
            dm_failure r = dm_check(&sup, now);
            if (r == DM_FAIL_NONE) {
                snprintf(got, sizeof(got), "feed");
            } else {
                snprintf(got, sizeof(got), "starve %s %s", sup.culprit,
                         FAILURES[r]);
            }
            if (strcmp(w[2], "feed") == 0) {
                snprintf(want, sizeof(want), "feed");
            } else {
                snprintf(want, sizeof(want), "starve %s %s", w[3], w[4]);
            }
        } else if (strcmp(op, "next") == 0) {
            uint64_t next = dm_next_deadline(&sup);
            if (next == DM_NO_DEADLINE) {
                snprintf(got, sizeof(got), "none");
            } else {
                snprintf(got, sizeof(got), "%llu", (unsigned long long)next);
            }
            snprintf(want, sizeof(want), "%s", w[2]);
        } else {
            snprintf(got, sizeof(got), "unknown step");
            snprintf(want, sizeof(want), "%s", op);
        }
        steps++;
        if (strcmp(got, want) != 0) {
            printf("FAIL %s:%d: want '%s', got '%s'\n", path, number, want, got);
            failed = 1;
        }
    }
    fclose(f);
    if (steps == 0) {
        printf("FAIL %s: no steps\n", path);
        return 1;
    }
    if (!failed) {
        printf("ok   %s (%d steps)\n", path, steps);
    }
    return failed;
}

int main(int argc, char **argv)
{
    int failed = argc < 2;
    for (int i = 1; i < argc; i++) {
        failed |= run(argv[i]);
    }
    return failed;
}
