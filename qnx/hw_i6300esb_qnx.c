/* QNX 8.0 glue for the Intel 6300ESB watchdog (QEMU: -device i6300esb).
 * Built with qcc and run on QNX 8.0 in QEMU; see docs/BUILD-QNX.md and
 * docs/API-SOURCES.md. Memory mapped registers (BAR 0) are used for the timer;
 * PCI configuration access needs I/O privilege (ThreadCtl), see below.
 * Mapping physical memory needs the PROCMGR_AID_MEM_PHYS ability; running
 * deadmand as root provides it.
 */
#include "hw_i6300esb_qnx.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>

#include <pci/pci.h>

static void say(hw_wd *h, int level, const char *fmt, ...)
{
    char msg[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (h->log != NULL) {
        h->log(level, msg);
    }
}

/* Read through the PCI library. Used only where there is no port I/O path
 * (not x86); on the QEMU test setup its result did not show the registers
 * written by port I/O (docs/BUILD-QNX.md), so x86 does not use it. */
__attribute__((unused)) static uint32_t cfg_read(void *ctx, unsigned off,
                                                 unsigned width)
{
    hw_wd *h = ctx;
    pci_bdf_t bdf = (pci_bdf_t)h->pci_bdf; /* the read calls take the bdf */
    uint8_t v8 = 0;
    uint16_t v16 = 0;
    uint32_t v32 = 0;

    switch (width) {
    case 1:
        pci_device_cfg_rd8(bdf, off, &v8);
        return v8;
    case 2:
        pci_device_cfg_rd16(bdf, off, &v16);
        return v16;
    default:
        pci_device_cfg_rd32(bdf, off, &v32);
        return v32;
    }
}

#if defined(__x86_64__) || defined(__i386__)
/* Configuration access with the exact access width, by port I/O (config
 * mechanism 1), for reads and writes. Found on the QEMU 11.1.4 / QNX 8.0.6
 * test setup: the QEMU i6300esb model only reacts to a 16 bit access at 0x60
 * and an 8 bit access at 0x68; the library calls did not start the timer and
 * their reads did not show the written values (see docs/BUILD-QNX.md). Needs
 * the I/O privilege that hw_wd_open already requested.
 *
 * Known limit: the address (0xCF8) and the data (0xCFC) are two separate
 * accesses and nothing here locks them against other users of the same ports
 * (for example the PCI server). The core therefore reads every write back and
 * repeats it (esb_cfg_write_checked), so a disturbed access is noticed and a
 * failure to confirm stops arming. A write that lands in another device before
 * it is noticed cannot be undone. */
#include <hw/inout.h>

static void cfg_select(const hw_wd *h, unsigned off)
{
    pci_bdf_t bdf = (pci_bdf_t)h->pci_bdf;

    out32(0xCF8, 0x80000000u | ((uint32_t)PCI_BUS(bdf) << 16) |
                     ((uint32_t)PCI_DEV(bdf) << 11) |
                     ((uint32_t)PCI_FUNC(bdf) << 8) | (off & 0xFCu));
}

static uint32_t cfg_read_pio(void *ctx, unsigned off, unsigned width)
{
    hw_wd *h = ctx;

    cfg_select(h, off);
    switch (width) {
    case 1:
        return in8(0xCFC + (off & 3u));
    case 2:
        return in16(0xCFC + (off & 2u));
    default:
        return in32(0xCFC);
    }
}

static void cfg_write_pio(void *ctx, unsigned off, unsigned width, uint32_t v)
{
    hw_wd *h = ctx;

    cfg_select(h, off);
    switch (width) {
    case 1:
        out8(0xCFC + (off & 3u), (uint8_t)v);
        break;
    case 2:
        out16(0xCFC + (off & 2u), (uint16_t)v);
        break;
    default:
        out32(0xCFC, v);
        break;
    }
}
#else
static void cfg_write(void *ctx, unsigned off, unsigned width, uint32_t v)
{
    hw_wd *h = ctx;
    pci_devhdl_t hdl = h->pci_handle;

    pci_err_t e;

    switch (width) {
    case 1:
        e = pci_device_cfg_wr8(hdl, off, (uint8_t)v, NULL);
        break;
    case 2:
        e = pci_device_cfg_wr16(hdl, off, (uint16_t)v, NULL);
        break;
    default:
        e = pci_device_cfg_wr32(hdl, off, v, NULL);
        break;
    }
    if (e != PCI_ERR_OK && h->cfg_err == 0) {
        h->cfg_err = (int)e; /* first failure, reported after arming */
    }
}
#endif

static uint32_t mmio_read(void *ctx, unsigned off, unsigned width)
{
    hw_wd *h = ctx;

    switch (width) {
    case 1:
        return *(volatile uint8_t *)(h->regs + off);
    case 2:
        return *(volatile uint16_t *)(h->regs + off);
    default:
        return *(volatile uint32_t *)(h->regs + off);
    }
}

static void mmio_write(void *ctx, unsigned off, unsigned width, uint32_t v)
{
    hw_wd *h = ctx;

    switch (width) {
    case 1:
        *(volatile uint8_t *)(h->regs + off) = (uint8_t)v;
        break;
    case 2:
        *(volatile uint16_t *)(h->regs + off) = (uint16_t)v;
        break;
    default:
        *(volatile uint32_t *)(h->regs + off) = v;
        break;
    }
}

int hw_wd_open(hw_wd *h, int dry_run, hw_log_fn log)
{
    memset(h, 0, sizeof(*h));
    h->dry_run = dry_run;
    h->log = log;
    if (dry_run) {
        say(h, HW_LOG_INFO, "dry run: no hardware watchdog is used");
        return 0;
    }

    /* The PCI library reads configuration space inside this process, through
     * the hardware module, with port I/O instructions. Without I/O privilege
     * the first such call dies with SIGSEGV. Needs root or the PROCMGR_AID_IO
     * ability. Must be requested by the thread that makes the PCI calls. */
    if (ThreadCtl(_NTO_TCTL_IO, 0) == -1) {
        say(h, HW_LOG_ERROR,
            "ThreadCtl(_NTO_TCTL_IO) failed: %s (run as root / PROCMGR_AID_IO)",
            strerror(errno));
        return -1;
    }
    pci_bdf_t bdf = pci_device_find(0, ESB_VENDOR_ID, ESB_DEVICE_ID,
                                    PCI_CCODE_ANY);
    if (bdf == PCI_BDF_NONE) {
        say(h, HW_LOG_ERROR,
            "no PCI device %04x:%04x found (start QEMU with -device i6300esb, "
            "or use --dry-run)",
            ESB_VENDOR_ID, ESB_DEVICE_ID);
        return -1;
    }
    pci_err_t err = PCI_ERR_OK;
    pci_devhdl_t hdl = pci_device_attach(bdf, pci_attachFlags_DEFAULT, &err);
    if (hdl == NULL) {
        say(h, HW_LOG_ERROR, "pci_device_attach failed (pci error %d)",
            (int)err);
        return -1;
    }
    h->pci_handle = hdl;
    h->pci_bdf = (unsigned int)bdf;

    pci_ba_t ba[6];
    int_t nba = 6;
    memset(ba, 0, sizeof(ba));
    err = pci_device_read_ba(hdl, &nba, ba, pci_reqType_e_UNSPECIFIED);
    if (err != PCI_ERR_OK) {
        say(h, HW_LOG_ERROR, "pci_device_read_ba failed (pci error %d)",
            (int)err);
        hw_wd_close(h);
        return -1;
    }
    int found = -1;
    for (int i = 0; i < nba && i < 6; i++) {
        if (ba[i].bar_num == 0 && ba[i].type == pci_asType_e_MEM) {
            found = i;
            break;
        }
    }
    if (found < 0 || ba[found].size < 0x10) {
        say(h, HW_LOG_ERROR, "memory BAR 0 of the watchdog not found");
        hw_wd_close(h);
        return -1;
    }
    /* Make sure memory decoding is on (command register, bit 1). The generic
     * cfg_rd/wr calls only cover offsets 0x40 and up, so use the command
     * register calls. A failure here is not fatal: the mapping may still work. */
    pci_cmd_t cmd = 0;
    if (pci_device_read_cmd(bdf, &cmd) == PCI_ERR_OK && !(cmd & 0x2)) {
        err = pci_device_write_cmd(hdl, (pci_cmd_t)(cmd | 0x2), NULL);
        if (err != PCI_ERR_OK) {
            say(h, HW_LOG_WARN,
                "could not enable memory decoding (pci error %d); trying the mapping anyway",
                (int)err);
        }
    }

    h->regs_len = (size_t)ba[found].size;
    void *p = mmap_device_memory(NULL, h->regs_len,
                                 PROT_READ | PROT_WRITE | PROT_NOCACHE, 0,
                                 (uint64_t)ba[found].addr);
    if (p == MAP_FAILED) {
        say(h, HW_LOG_ERROR,
            "mmap_device_memory failed: %s (run as root / PROCMGR_AID_MEM_PHYS)",
            strerror(errno));
        hw_wd_close(h);
        return -1;
    }
    h->regs = p;
    h->bus.ctx = h;
#if defined(__x86_64__) || defined(__i386__)
    h->bus.cfg_read = cfg_read_pio;
    h->bus.cfg_write = cfg_write_pio;
#else
    h->bus.cfg_read = cfg_read;
    h->bus.cfg_write = cfg_write;
#endif
    h->bus.mmio_read = mmio_read;
    h->bus.mmio_write = mmio_write;
    say(h, HW_LOG_INFO, "6300ESB found, registers at physical 0x%llx",
        (unsigned long long)ba[found].addr);
    return 0;
}

int hw_wd_take_reset_flag(hw_wd *h)
{
    if (h->dry_run || h->regs == NULL) {
        return -1;
    }
    int was = esb_caused_last_reset(&h->bus);
    if (was) {
        esb_clear_reset_flag(&h->bus);
    }
    return was;
}

int hw_wd_arm(hw_wd *h, uint32_t timeout_ms)
{
    if (h->dry_run) {
        if (esb_ticks_for_ms(timeout_ms) == 0) {
            say(h, HW_LOG_ERROR, "timeout %u ms is out of range for the chip",
                (unsigned)timeout_ms);
            return -1;
        }
        say(h, HW_LOG_INFO, "dry run: would arm the watchdog, timeout %u ms",
            (unsigned)timeout_ms);
        return 0;
    }
    int r = esb_arm(&h->bus, timeout_ms);
    if (r == -1) {
        say(h, HW_LOG_ERROR, "timeout %u ms is out of range for the chip",
            (unsigned)timeout_ms);
    } else if (r == -2) {
        say(h, HW_LOG_ERROR, "watchdog is locked in the disabled state");
    } else if (r == -3) {
        say(h, HW_LOG_ERROR,
            "a configuration write was not confirmed by reading it back; "
            "the watchdog is not armed");
    } else {
        say(h, HW_LOG_INFO, "watchdog armed, timeout about %u ms",
            (unsigned)timeout_ms);
    }
    if (h->cfg_err != 0) {
        say(h, HW_LOG_WARN, "a PCI configuration write reported error %d",
            h->cfg_err);
    }
    return r;
}

void hw_wd_feed(hw_wd *h)
{
    h->feeds++;
    if (h->dry_run) {
        if (h->feeds == 1 || h->feeds % 50 == 0) {
            char m[64];
            snprintf(m, sizeof(m), "dry run: feed #%lu (not written)",
                     h->feeds);
            if (h->log != NULL) {
                h->log(HW_LOG_INFO, m);
            }
        }
        return;
    }
    esb_kick(&h->bus);
}

int hw_wd_disarm(hw_wd *h)
{
    if (h->dry_run || h->regs == NULL) {
        return 0;
    }
    if (esb_disarm(&h->bus) != 0) {
        say(h, HW_LOG_WARN,
            "the enable bit is still set after the disarm request (locked device?)");
        return -1;
    }
    return 0;
}

void hw_wd_close(hw_wd *h)
{
    if (h->regs != NULL) {
        munmap_device_memory((void *)h->regs, h->regs_len);
        h->regs = NULL;
    }
    if (h->pci_handle != NULL) {
        pci_device_detach(h->pci_handle);
        h->pci_handle = NULL;
    }
}
