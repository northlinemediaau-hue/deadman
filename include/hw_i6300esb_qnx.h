/* QNX glue for core/dm_i6300esb.c: finds the device on the PCI bus, maps its
 * registers and offers a small feed interface to deadmand. With dry_run set,
 * no hardware is touched and feed calls are only counted and logged.
 */
#ifndef HW_I6300ESB_QNX_H
#define HW_I6300ESB_QNX_H

#include <stddef.h>
#include <stdint.h>

#include "dm_i6300esb.h"

#define HW_LOG_INFO 0
#define HW_LOG_WARN 1
#define HW_LOG_ERROR 2

typedef void (*hw_log_fn)(int level, const char *msg);

typedef struct {
    int dry_run;
    hw_log_fn log;
    unsigned long feeds;
    /* real hardware only: */
    void *pci_handle;      /* pci_devhdl_t, used for writes */
    unsigned int pci_bdf;  /* pci_bdf_t, used for config reads */
    volatile uint8_t *regs;
    size_t regs_len;
    int cfg_err; /* first PCI library config write error (not x86 path), 0 if none */
    esb_bus bus;
} hw_wd;

/* 0 on success, -1 on failure (reason already logged). */
int hw_wd_open(hw_wd *h, int dry_run, hw_log_fn log);
/* 1 if the previous reset was caused by this watchdog, 0 if not, -1 unknown.
 * Clears the flag. Call before hw_wd_arm. */
int hw_wd_take_reset_flag(hw_wd *h);
/* 0 on success, else the esb_arm code (-1 range, -2 locked, -3 not confirmed). */
int hw_wd_arm(hw_wd *h, uint32_t timeout_ms);
void hw_wd_feed(hw_wd *h);
/* 0 if the device was read back as disarmed (or in a dry run), -1 if not. */
int hw_wd_disarm(hw_wd *h);
void hw_wd_close(hw_wd *h);

#endif
