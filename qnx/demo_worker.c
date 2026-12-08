/* Demo client: registers with deadmand, beats, then hangs or crashes on
 * request. usage:
 *   demo_worker NAME INTERVAL_MS [--required] [--hang-after SEC]
 *               [--crash-after SEC] [--dup] [--child] [--exec-child]
 * A hang keeps the file descriptor open but stops beating. A crash ends the
 * process with SIGABRT; the kernel then closes the descriptor.
 * --dup   duplicates the descriptor and closes the original, so the program
 *         keeps using a dup()ed descriptor (tests that the death is still seen).
 * --child forks a child that inherits the descriptor and just sleeps. The
 *         open file description then outlives a crashed parent, so deadmand
 *         sees no close until the child ends (documented limit).
 * --exec-child forks a child that runs another program (sleep). The
 *         descriptor is close-on-exec, so after the exec the child no longer
 *         holds it and a crashed parent is seen at once.
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "deadman.h"

static void sleep_ms(unsigned ms)
{
    struct timespec ts = {ms / 1000u, (long)(ms % 1000u) * 1000000L};
    nanosleep(&ts, NULL);
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: demo_worker NAME INTERVAL_MS [--required] "
            "[--hang-after SEC] [--crash-after SEC] [--dup] [--child] "
            "[--exec-child]\n");
    exit(2);
}

int main(int argc, char **argv)
{
    long hang_after = -1, crash_after = -1;
    int required = 0, use_dup = 0, use_child = 0, use_exec_child = 0;

    if (argc < 3) {
        usage();
    }
    const char *name = argv[1];
    long interval = strtol(argv[2], NULL, 10);
    if (interval <= 0) {
        usage();
    }
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--required") == 0) {
            required = 1;
        } else if (strcmp(argv[i], "--hang-after") == 0 && i + 1 < argc) {
            hang_after = strtol(argv[++i], NULL, 10);
        } else if (strcmp(argv[i], "--dup") == 0) {
            use_dup = 1;
        } else if (strcmp(argv[i], "--child") == 0) {
            use_child = 1;
        } else if (strcmp(argv[i], "--exec-child") == 0) {
            use_exec_child = 1;
        } else if (strcmp(argv[i], "--crash-after") == 0 && i + 1 < argc) {
            crash_after = strtol(argv[++i], NULL, 10);
        } else {
            usage();
        }
    }
    setvbuf(stdout, NULL, _IOLBF, 0);

    int fd = deadman_open();
    if (fd < 0) {
        fprintf(stderr, "%s: cannot open %s: %s\n", name, DEADMAN_PATH,
                strerror(errno));
        return 1;
    }
    int err = deadman_register(fd, name, (unsigned)interval, required);
    if (err != 0) {
        fprintf(stderr, "%s: register failed: %s\n", name, strerror(err));
        return 1;
    }
    printf("%s: registered, interval %ld ms%s\n", name, interval,
           required ? ", required" : "");

    if (use_dup) {
        int fd2 = dup(fd);
        if (fd2 < 0) {
            fprintf(stderr, "%s: dup failed: %s\n", name, strerror(errno));
            return 1;
        }
        close(fd);
        fd = fd2;
        printf("%s: using a dup()ed descriptor\n", name);
    }
    if (use_child) {
        pid_t c = fork();
        if (c == 0) {
            for (;;) {
                sleep(1000);
            }
        }
        printf("%s: child %ld holds the descriptor too\n", name, (long)c);
    }
    if (use_exec_child) {
        pid_t c = fork();
        if (c == 0) {
            execlp("sleep", "sleep", "1000", (char *)NULL);
            _exit(127);
        }
        printf("%s: child %ld started another program (descriptor is "
               "close-on-exec)\n", name, (long)c);
    }
    unsigned period = (unsigned)(interval / 3 > 0 ? interval / 3 : 1);
    double start = now_s();
    for (;;) {
        double t = now_s() - start;
        if (crash_after >= 0 && t >= (double)crash_after) {
            printf("%s: crashing now\n", name);
            abort();
        }
        if (hang_after >= 0 && t >= (double)hang_after) {
            printf("%s: hanging now (no more beats)\n", name);
            for (;;) {
                sleep_ms(1000);
            }
        }
        err = deadman_beat(fd);
        if (err != 0) {
            fprintf(stderr, "%s: beat failed: %s\n", name, strerror(err));
            return 1;
        }
        sleep_ms(period);
    }
}
