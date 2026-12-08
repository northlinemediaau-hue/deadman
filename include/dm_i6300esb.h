/* Register sequences for the Intel 6300ESB watchdog (PCI 8086:25ab), the
 * device QEMU emulates with "-device i6300esb".
 *
 * The caller supplies the bus accessors, so the same code runs against real
 * mapped registers on QNX and against a fake device in the host tests.
 * Access widths matter: a preload must be written 32 bits wide and the reload
 * register 16 bits wide, each after its own two-step unlock.
 */
#ifndef DM_I6300ESB_H
#define DM_I6300ESB_H

#include <stdint.h>

#define ESB_VENDOR_ID 0x8086u
#define ESB_DEVICE_ID 0x25abu

/* PCI configuration space */
#define ESB_CFG_CONFIG 0x60u /* 16 bit */
#define ESB_CFG_LOCK 0x68u   /* 8 bit */
/* Memory mapped registers (BAR 0) */
#define ESB_TIMER1 0x00u
#define ESB_TIMER2 0x04u
#define ESB_RELOAD 0x0cu

#define ESB_CONFIG_NO_REBOOT 0x20u
#define ESB_CONFIG_1MHZ 0x04u
#define ESB_CONFIG_IRQ_OFF 0x03u
#define ESB_CONFIG_MASK 0x27u /* bits that are compared when reading back */
#define ESB_LOCK_MASK 0x03u
#define ESB_CFG_TRIES 3
#define ESB_LOCK_LOCKED 0x01u
#define ESB_LOCK_ENABLE 0x02u
#define ESB_RELOAD_KICK 0x0100u
#define ESB_RELOAD_TIMED_OUT 0x0200u
#define ESB_UNLOCK1 0x80u
#define ESB_UNLOCK2 0x86u

#define ESB_TICK_NS 983040u /* 1 kHz mode: 32768 PCI clocks of 30 ns */
#define ESB_TICKS_MAX 0xfffffu

typedef struct {
    void *ctx;
    uint32_t (*cfg_read)(void *ctx, unsigned offset, unsigned width);
    void (*cfg_write)(void *ctx, unsigned offset, unsigned width, uint32_t v);
    uint32_t (*mmio_read)(void *ctx, unsigned offset, unsigned width);
    void (*mmio_write)(void *ctx, unsigned offset, unsigned width, uint32_t v);
} esb_bus; /* width is 1, 2 or 4 bytes */

/* Ticks to preload in each of the two stages so that the reset happens about
 * timeout_ms after the last kick (rounded up). 0 means out of range. */
uint32_t esb_ticks_for_ms(uint32_t timeout_ms);

/* Writes a configuration register and reads it back with the same width. Only
 * the bits in mask are compared. Tries up to ESB_CFG_TRIES times, because the
 * configuration access on x86 is two separate port accesses that another user
 * of the same ports can disturb. 0 if the value was read back, -1 if not. */
int esb_cfg_write_checked(const esb_bus *bus, unsigned offset, unsigned width,
                          uint32_t v, uint32_t mask);

/* 0 on success, -1 if the timeout is out of range, -2 if the device is locked
 * in the disabled state, -3 if a configuration write could not be confirmed by
 * reading it back (cfg_read must show the real device state). */
int esb_arm(const esb_bus *bus, uint32_t timeout_ms);
void esb_kick(const esb_bus *bus);
/* 0 if the enable bit was read back as cleared, -1 if not (for example a
 * locked device). */
int esb_disarm(const esb_bus *bus);
int esb_caused_last_reset(const esb_bus *bus);
void esb_clear_reset_flag(const esb_bus *bus);

#endif
