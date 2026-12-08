/* Checks the register sequences against a fake 6300ESB that, like the QEMU
 * device model, ignores writes of the wrong width or without the unlock.
 * The fake can also lose configuration writes (as when another user of the
 * PCI configuration ports disturbs the two-step access), return nothing useful
 * on reads, or ignore a disarm. */
#include <stdio.h>
#include <string.h>

#include "dm_i6300esb.h"

typedef struct {
    uint32_t config, lock, timer1, timer2;
    int unlock, kicks, reset_flag;
    int drop_cfg_writes; /* number of coming config writes that are lost */
    int blind_reads;     /* config reads return 0 whatever the state */
    int stuck_enabled;   /* a write of 0 to the lock register is ignored */
    int cfg_write_count;
} fake;

static uint32_t cfg_read(void *ctx, unsigned off, unsigned width)
{
    fake *d = ctx;
    if (d->blind_reads) {
        return 0;
    }
    if (off == ESB_CFG_CONFIG && width == 2) {
        return d->config;
    }
    return off == ESB_CFG_LOCK && width == 1 ? d->lock : 0;
}

static void cfg_write(void *ctx, unsigned off, unsigned width, uint32_t v)
{
    fake *d = ctx;
    d->cfg_write_count++;
    if (d->drop_cfg_writes > 0) {
        d->drop_cfg_writes--;
        return;
    }
    if (off == ESB_CFG_CONFIG && width == 2) {
        d->config = v;
    } else if (off == ESB_CFG_LOCK && width == 1 &&
               !(d->lock & ESB_LOCK_LOCKED) &&
               !(d->stuck_enabled && v == 0)) {
        d->lock = v;
    }
}

static uint32_t mmio_read(void *ctx, unsigned off, unsigned width)
{
    fake *d = ctx;
    return off == ESB_RELOAD && width == 2 && d->reset_flag
               ? ESB_RELOAD_TIMED_OUT
               : 0;
}

static void mmio_write(void *ctx, unsigned off, unsigned width, uint32_t v)
{
    fake *d = ctx;
    if (off == ESB_RELOAD && v == ESB_UNLOCK1) {
        d->unlock = 1;
    } else if (off == ESB_RELOAD && v == ESB_UNLOCK2 && d->unlock == 1) {
        d->unlock = 2;
    } else if (d->unlock == 2) {
        if (width == 4 && off == ESB_TIMER1) {
            d->timer1 = v & ESB_TICKS_MAX;
        } else if (width == 4 && off == ESB_TIMER2) {
            d->timer2 = v & ESB_TICKS_MAX;
        } else if (width == 2 && off == ESB_RELOAD) {
            d->kicks += (v & ESB_RELOAD_KICK) != 0;
            if (v & ESB_RELOAD_TIMED_OUT) {
                d->reset_flag = 0;
            }
        }
        d->unlock = 0;
    }
}

static int failures;
#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            printf("FAIL line %d: %s\n", __LINE__, #x);                       \
            failures++;                                                       \
        }                                                                     \
    } while (0)

int main(void)
{
    fake d = {.config = 0, .timer1 = ESB_TICKS_MAX, .timer2 = ESB_TICKS_MAX};
    esb_bus bus = {&d, cfg_read, cfg_write, mmio_read, mmio_write};

    CHECK(esb_ticks_for_ms(0) == 0);
    CHECK(esb_ticks_for_ms(2000) == 1018); /* 1000 ms / 0.98304 ms, rounded up */
    CHECK(esb_ticks_for_ms(UINT32_MAX) == 0);

    CHECK(esb_arm(&bus, 0) == -1);
    CHECK(d.lock == 0);
    CHECK(esb_arm(&bus, 2000) == 0);
    CHECK(d.timer1 == 1018 && d.timer2 == 1018);
    CHECK(d.lock == ESB_LOCK_ENABLE);
    CHECK((d.config & ESB_CONFIG_NO_REBOOT) == 0);
    CHECK(d.kicks == 1);

    esb_kick(&bus);
    CHECK(d.kicks == 2);

    d.reset_flag = 1;
    CHECK(esb_caused_last_reset(&bus));
    esb_clear_reset_flag(&bus);
    CHECK(!esb_caused_last_reset(&bus));
    CHECK(d.kicks == 2); /* clearing the flag must not feed the watchdog */

    CHECK(esb_disarm(&bus) == 0);
    CHECK(d.lock == 0);

    d.lock = ESB_LOCK_LOCKED;
    CHECK(esb_arm(&bus, 2000) == -2);

    /* H1: the first write of each register is lost (disturbed access). The
     * write is read back and repeated, so arming still succeeds. */
    memset(&d, 0, sizeof(d));
    d.drop_cfg_writes = 1;
    CHECK(esb_arm(&bus, 2000) == 0);
    CHECK((d.config & ESB_CONFIG_MASK) == ESB_CONFIG_IRQ_OFF);
    CHECK(d.lock == ESB_LOCK_ENABLE);
    CHECK(d.cfg_write_count == 3); /* config twice, lock once */

    /* ... two lost writes in a row are still repaired (3 tries) ... */
    memset(&d, 0, sizeof(d));
    d.drop_cfg_writes = 2;
    CHECK(esb_arm(&bus, 2000) == 0);
    CHECK(d.lock == ESB_LOCK_ENABLE);

    /* ... but if every write is lost, arming reports it (-3) and starts
     * nothing: no timer preload, no enable bit, no kick. */
    memset(&d, 0, sizeof(d));
    d.drop_cfg_writes = 1000;
    CHECK(esb_arm(&bus, 2000) == -3);
    CHECK(d.lock == 0 && d.timer1 == 0 && d.kicks == 0);
    CHECK(d.cfg_write_count == ESB_CFG_TRIES);

    /* a write is confirmed only if it reads back; one to a register the
     * device does not have never does */
    memset(&d, 0, sizeof(d));
    CHECK(esb_cfg_write_checked(&bus, ESB_CFG_CONFIG, 2, ESB_CONFIG_IRQ_OFF,
                                ESB_CONFIG_MASK) == 0);
    CHECK(esb_cfg_write_checked(&bus, 0x70, 1, 0x55, 0xff) == -1);

    /* M1: reads that do not show the device state (as a library read did on
     * the test setup) can no longer pass for a good arming. */
    memset(&d, 0, sizeof(d));
    d.blind_reads = 1;
    CHECK(esb_arm(&bus, 2000) == -3);
    CHECK(d.kicks == 0);

    /* M1: a disarm that does not take effect is reported. */
    memset(&d, 0, sizeof(d));
    CHECK(esb_arm(&bus, 2000) == 0);
    d.stuck_enabled = 1;
    CHECK(esb_disarm(&bus) == -1);
    CHECK(d.lock == ESB_LOCK_ENABLE);

    printf(failures ? "%d failure(s)\n" : "ok   i6300esb register tests\n",
           failures);
    return failures != 0;
}
