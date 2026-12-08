#include "dm_i6300esb.h"

static void unlock(const esb_bus *bus)
{
    bus->mmio_write(bus->ctx, ESB_RELOAD, 2, ESB_UNLOCK1);
    bus->mmio_write(bus->ctx, ESB_RELOAD, 2, ESB_UNLOCK2);
}

int esb_cfg_write_checked(const esb_bus *bus, unsigned offset, unsigned width,
                          uint32_t v, uint32_t mask)
{
    for (int attempt = 0; attempt < ESB_CFG_TRIES; attempt++) {
        bus->cfg_write(bus->ctx, offset, width, v);
        if ((bus->cfg_read(bus->ctx, offset, width) & mask) == (v & mask)) {
            return 0;
        }
    }
    return -1;
}

uint32_t esb_ticks_for_ms(uint32_t timeout_ms)
{
    /* Half the time in each stage, rounded up. */
    uint64_t stage_ns = (uint64_t)timeout_ms * 500000u;
    uint64_t ticks = (stage_ns + ESB_TICK_NS - 1u) / ESB_TICK_NS;

    if (ticks == 0 || ticks > ESB_TICKS_MAX) {
        return 0;
    }
    return (uint32_t)ticks;
}

int esb_arm(const esb_bus *bus, uint32_t timeout_ms)
{
    uint32_t ticks = esb_ticks_for_ms(timeout_ms);
    if (ticks == 0) {
        return -1;
    }
    uint32_t lock = bus->cfg_read(bus->ctx, ESB_CFG_LOCK, 1);
    if ((lock & ESB_LOCK_LOCKED) && !(lock & ESB_LOCK_ENABLE)) {
        return -2;
    }
    /* reboot on timeout, 1 kHz, no stage-one interrupt */
    if (esb_cfg_write_checked(bus, ESB_CFG_CONFIG, 2, ESB_CONFIG_IRQ_OFF,
                              ESB_CONFIG_MASK) != 0) {
        return -3;
    }
    unlock(bus);
    bus->mmio_write(bus->ctx, ESB_TIMER1, 4, ticks);
    unlock(bus);
    bus->mmio_write(bus->ctx, ESB_TIMER2, 4, ticks);
    if (!(lock & ESB_LOCK_ENABLE) &&
        esb_cfg_write_checked(bus, ESB_CFG_LOCK, 1, ESB_LOCK_ENABLE,
                              ESB_LOCK_MASK) != 0) {
        return -3;
    }
    esb_kick(bus); /* start from the new preload even if already running */
    return 0;
}

void esb_kick(const esb_bus *bus)
{
    unlock(bus);
    bus->mmio_write(bus->ctx, ESB_RELOAD, 2, ESB_RELOAD_KICK);
}

int esb_disarm(const esb_bus *bus)
{
    return esb_cfg_write_checked(bus, ESB_CFG_LOCK, 1, 0, ESB_LOCK_MASK);
}

int esb_caused_last_reset(const esb_bus *bus)
{
    return (bus->mmio_read(bus->ctx, ESB_RELOAD, 2) & ESB_RELOAD_TIMED_OUT) != 0;
}

void esb_clear_reset_flag(const esb_bus *bus)
{
    unlock(bus);
    bus->mmio_write(bus->ctx, ESB_RELOAD, 2, ESB_RELOAD_TIMED_OUT);
}
