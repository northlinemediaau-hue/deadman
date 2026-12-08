/* deadmand: resource manager at /dev/deadman (QNX 8.0).
 *
 * Feeds the hardware watchdog only while the supervisor core says every
 * registered program is healthy. Single threaded: client messages and the
 * timer pulse are handled one at a time by the dispatch loop, so the
 * supervisor needs no locking.
 *
 * usage: deadmand [--dry-run] [--timeout MS] [--tick MS] [--grace MS]
 *                 [--require NAME]... [--path PATH] [--mode OCTAL]
 *                 [--disarm-on-exit]
 * Built with qcc and run on QNX 8.0 in QEMU; see docs/BUILD-QNX.md.
 */
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/slog2.h>

#include "deadman.h"
#include "hw_i6300esb_qnx.h"

#define STATUS_MAX 4096

/* One entry per open file description (OCB) that registered or read the status.
 * Keyed by the OCB pointer so the OCB type does not have to be extended.
 * A reader gets a snapshot of the status text when it reads at offset 0, so a
 * status read in several chunks is always consistent. */
typedef struct {
    const void *ocb;
    int registered;
    char name[DM_NAME_MAX];
    int has_snap;
    size_t snap_len;
    char snap[STATUS_MAX];
} owner;

static dm_supervisor sup;
static hw_wd hw;
static owner owners[2 * DM_CLIENTS_MAX];
static slog2_buffer_t slog;
static int slog_ok;
static volatile sig_atomic_t stop_requested;

static int cfg_dry_run;
static uint32_t cfg_timeout_ms = 5000, cfg_tick_ms = 100, cfg_grace_ms = 10000;
static uint32_t cfg_mode = 0660; /* permission bits of the device node */
static int cfg_disarm_on_exit;
static const char *cfg_path = DEADMAN_PATH;

static int starved;       /* feeding has stopped */
static uint64_t starved_at_ms;
static uint64_t last_feed_ms;
static int expiry_reported;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void logmsg(int sev, const char *fmt, ...)
{
    char msg[300];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    fprintf(stderr, "deadmand: %s\n", msg);
    if (slog_ok) {
        slog2f(slog, 0, (uint8_t)sev, "%s", msg);
    }
}

static void hw_log(int level, const char *msg)
{
    logmsg(level == HW_LOG_ERROR  ? SLOG2_ERROR
           : level == HW_LOG_WARN ? SLOG2_WARNING
                                  : SLOG2_INFO,
           "%s", msg);
}

static void slog_setup(void)
{
    slog2_buffer_set_config_t cfg;

    memset(&cfg, 0, sizeof(cfg));
    cfg.buffer_set_name = "deadmand";
    cfg.num_buffers = 1;
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "main";
    cfg.buffer_config[0].num_pages = 2;
    slog_ok = slog2_register(&cfg, &slog, 0) == 0;
    if (!slog_ok) {
        fprintf(stderr, "deadmand: slog2_register failed, logging to stderr only\n");
    }
}

/* ---- owners table ---- */

static owner *owner_find(const void *ocb)
{
    for (size_t i = 0; i < sizeof(owners) / sizeof(owners[0]); i++) {
        if (owners[i].ocb == ocb) {
            return &owners[i];
        }
    }
    return NULL;
}

/* The entry of this OCB, created if there is none. NULL if the table is full. */
static owner *owner_slot(const void *ocb)
{
    owner *o = owner_find(ocb);
    if (o == NULL) {
        o = owner_find(NULL);
        if (o != NULL) {
            memset(o, 0, sizeof(*o));
            o->ocb = ocb;
        }
    }
    return o;
}

/* The entry of this OCB only if it has registered. */
static owner *owner_registered(const void *ocb)
{
    owner *o = owner_find(ocb);
    return (o != NULL && o->registered) ? o : NULL;
}

/* ---- supervisor reaction ---- */

static void starve_if_failed(uint64_t now)
{
    dm_failure f = dm_check(&sup, now);
    if (f == DM_FAIL_NONE || starved) {
        return;
    }
    starved = 1;
    starved_at_ms = now;
    logmsg(SLOG2_CRITICAL,
           "program '%s' %s: STOPPED feeding the watchdog; the machine resets "
           "in at most %u ms%s",
           sup.culprit, dm_failure_text(f), (unsigned)cfg_timeout_ms,
           cfg_dry_run ? " (dry run: nothing will reset)" : "");
}

/* ---- resource manager handlers ---- */

static resmgr_connect_funcs_t connect_funcs;
static resmgr_io_funcs_t io_funcs;
static iofunc_attr_t attr;

static int io_close_ocb(resmgr_context_t *ctp, void *reserved,
                        RESMGR_OCB_T *ocb)
{
    owner *o = owner_find(ocb);

    if (o != NULL) {
        uint64_t t = now_ms();
        char name[DM_NAME_MAX];
        int was_registered = o->registered;
        strcpy(name, o->name);
        memset(o, 0, sizeof(*o)); /* free the slot first (ocb becomes NULL) */
        if (was_registered) {
            if (dm_client_died(&sup, name, t) == DM_OK) {
                logmsg(SLOG2_ERROR, "'%s' closed /dev/deadman without goodbye",
                       name);
            }
            starve_if_failed(t);
        }
    }
    return iofunc_close_ocb_default(ctp, reserved, ocb);
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb)
{
    int status = iofunc_read_verify(ctp, msg, ocb, NULL);
    if (status != EOK) {
        return status;
    }
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) {
        return ENOSYS;
    }
    owner *o = owner_slot(ocb);
    if (o == NULL) {
        return EBUSY; /* too many open descriptors */
    }
    if (ocb->offset == 0 || !o->has_snap) {
        uint64_t t = now_ms();
        starve_if_failed(t);
        o->snap_len = dm_status_format(&sup, t, o->snap, sizeof(o->snap));
        o->has_snap = 1;
    }
    char *text = o->snap;
    size_t len = o->snap_len;
    size_t off = (size_t)ocb->offset;
    size_t left = off < len ? len - off : 0;
    size_t n = (size_t)msg->i.nbytes < left ? (size_t)msg->i.nbytes : left;

    if (n > 0) {
        SETIOV(ctp->iov, text + off, n);
        _IO_SET_READ_NBYTES(ctp, n);
        ocb->offset += n;
        return _RESMGR_NPARTS(1);
    }
    _IO_SET_READ_NBYTES(ctp, 0);
    return _RESMGR_NPARTS(0);
}

static int do_register(const void *ocb, const void *data, size_t nbytes,
                       size_t received)
{
    deadman_register_t m;
    char name[DM_NAME_MAX];
    uint64_t t = now_ms();

    /* The length field is the sender's claim: the payload must really have
     * arrived, or the copy below would read stale bytes of the buffer. */
    if (!dm_proto_payload_ok(nbytes, received, sizeof(io_devctl_t),
                             sizeof(m))) {
        return EINVAL;
    }
    memcpy(&m, data, sizeof(m));
    if (dm_proto_check_register(&m, name) != DM_OK) {
        return EINVAL;
    }
    if (owner_registered(ocb) != NULL) {
        return EALREADY;
    }
    dm_result r = dm_register(&sup, name, m.interval_ms, t);
    if (r == DM_OK && (m.flags & DM_REG_REQUIRED)) {
        /* Registered first, so a late required client is not blamed as
         * absent by the check inside dm_register. */
        dm_result q = dm_require(&sup, name);
        if (q != DM_OK && q != DM_E_DUPLICATE) {
            dm_unregister(&sup, name, t);
            r = q;
        }
    }
    owner *slot = (r == DM_OK) ? owner_slot(ocb) : NULL;
    if (r == DM_OK && slot == NULL) {
        dm_unregister(&sup, name, t);
        r = DM_E_FULL;
    } else if (slot != NULL) {
        slot->registered = 1;
        strcpy(slot->name, name);
    }
    if (r == DM_OK) {
        logmsg(SLOG2_INFO, "registered '%s', interval %u ms%s", name,
               (unsigned)m.interval_ms,
               (m.flags & DM_REG_REQUIRED) ? ", required" : "");
    }
    starve_if_failed(t);
    return dm_result_errno(r);
}

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg,
                     RESMGR_OCB_T *ocb)
{
    int status = iofunc_devctl_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT) {
        return status;
    }
    int dcmd = msg->i.dcmd;
    void *data = _DEVCTL_DATA(msg->i);
    int err = 0;
    size_t reply = 0;
    owner *o = owner_registered(ocb);
    uint64_t t = now_ms();

    if (dcmd == DCMD_DEADMAN_REGISTER) {
        err = do_register(ocb, data, (size_t)msg->i.nbytes,
                          ctp->info.msglen > 0 ? (size_t)ctp->info.msglen : 0);
    } else if (dcmd == DCMD_DEADMAN_BEAT) {
        err = o == NULL ? ENOENT : dm_result_errno(dm_beat(&sup, o->name, t));
        starve_if_failed(t);
    } else if (dcmd == DCMD_DEADMAN_GOODBYE) {
        if (o == NULL) {
            err = ENOENT;
        } else {
            dm_result r = dm_unregister(&sup, o->name, t);
            err = dm_result_errno(r);
            if (r == DM_OK) {
                logmsg(SLOG2_INFO, "'%s' said goodbye", o->name);
                o->registered = 0;
            }
        }
        starve_if_failed(t);
    } else if (dcmd == DCMD_DEADMAN_STATE) {
        deadman_state_t st;
        if ((size_t)msg->i.nbytes < sizeof(st)) {
            return EINVAL;
        }
        memset(&st, 0, sizeof(st));
        starve_if_failed(t);
        st.failure = (uint32_t)sup.failure;
        strcpy(st.culprit, sup.culprit);
        memcpy(data, &st, sizeof(st));
        reply = sizeof(st);
    } else {
        return ENOSYS;
    }
    if (err != 0) {
        return err;
    }
    memset(&msg->o, 0, sizeof(msg->o));
    msg->o.ret_val = 0;
    msg->o.nbytes = (int32_t)reply;
    return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + reply);
}

/* ---- timer pulse ---- */

static int tick(message_context_t *ctp, int code, unsigned flags, void *handle)
{
    (void)ctp;
    (void)code;
    (void)flags;
    (void)handle;
    uint64_t t = now_ms();

    starve_if_failed(t);
    if (!starved) {
        hw_wd_feed(&hw);
        last_feed_ms = t;
    } else if (!expiry_reported && cfg_dry_run &&
               t >= last_feed_ms + cfg_timeout_ms) {
        expiry_reported = 1;
        logmsg(SLOG2_CRITICAL,
               "dry run: the hardware watchdog would have expired now "
               "(%llu ms after the last feed); the machine would reset",
               (unsigned long long)(t - last_feed_ms));
    }
    return 0;
}

static int start_timer(dispatch_t *dpp)
{
    int code = pulse_attach(dpp, MSG_FLAG_ALLOC_PULSE, 0, tick, NULL);
    if (code == -1) {
        return -1;
    }
    int coid = message_connect(dpp, MSG_FLAG_SIDE_CHANNEL);
    if (coid == -1) {
        return -1;
    }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, SIGEV_PULSE_PRIO_INHERIT, code, 0);
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) == -1) {
        return -1;
    }
    struct itimerspec its;
    its.it_value.tv_sec = cfg_tick_ms / 1000u;
    its.it_value.tv_nsec = (long)(cfg_tick_ms % 1000u) * 1000000L;
    its.it_interval = its.it_value;
    return timer_settime(tid, 0, &its, NULL);
}

/* ---- main ---- */

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: deadmand [--dry-run] [--timeout MS] [--tick MS] "
            "[--grace MS] [--require NAME]... [--path PATH] "
            "[--mode OCTAL] [--disarm-on-exit]\n");
    exit(2);
}

/* A numeric option must be a whole number inside its range, else the usage
 * message is printed and the program ends. */
static void number_arg(const char *opt, const char *text, unsigned base,
                       uint32_t max, uint32_t *out)
{
    if (dm_parse_u32(text, base, max, out) != 0) {
        fprintf(stderr,
                "deadmand: bad value '%s' for %s (whole %s number, at most %lu)\n",
                text, opt, base == 8 ? "octal" : "decimal",
                (unsigned long)max);
        usage();
    }
}

int main(int argc, char **argv)
{
    const char *required[DM_REQUIRED_MAX];
    int nreq = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--dry-run") == 0) {
            cfg_dry_run = 1;
        } else if (strcmp(argv[i], "--disarm-on-exit") == 0) {
            cfg_disarm_on_exit = 1;
        } else if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc) {
            number_arg(argv[i], argv[i + 1], 10, UINT32_MAX, &cfg_timeout_ms);
            i++;
        } else if (strcmp(argv[i], "--tick") == 0 && i + 1 < argc) {
            number_arg(argv[i], argv[i + 1], 10, UINT32_MAX, &cfg_tick_ms);
            i++;
        } else if (strcmp(argv[i], "--grace") == 0 && i + 1 < argc) {
            number_arg(argv[i], argv[i + 1], 10, UINT32_MAX, &cfg_grace_ms);
            i++;
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            number_arg(argv[i], argv[i + 1], 8, 0777, &cfg_mode);
            i++;
        } else if (strcmp(argv[i], "--path") == 0 && i + 1 < argc) {
            cfg_path = argv[++i];
        } else if (strcmp(argv[i], "--require") == 0 && i + 1 < argc &&
                   nreq < DM_REQUIRED_MAX) {
            required[nreq++] = argv[++i];
        } else {
            usage();
        }
    }
    if (!dm_timing_ok(cfg_timeout_ms, cfg_tick_ms)) {
        fprintf(stderr, "deadmand: --timeout must be at least 4 times --tick\n");
        return 2;
    }

    slog_setup();
    if (hw_wd_open(&hw, cfg_dry_run, hw_log) != 0) {
        return 1;
    }
    int was = hw_wd_take_reset_flag(&hw);
    if (was == 1) {
        logmsg(SLOG2_WARNING, "the previous reset was caused by the watchdog");
    }

    dm_init(&sup, now_ms(), cfg_grace_ms);
    for (int i = 0; i < nreq; i++) {
        if (dm_require(&sup, required[i]) != DM_OK) {
            fprintf(stderr, "deadmand: bad --require '%s'\n", required[i]);
            return 2;
        }
    }

    dispatch_t *dpp = dispatch_create();
    if (dpp == NULL) {
        logmsg(SLOG2_ERROR, "dispatch_create failed: %s", strerror(errno));
        return 1;
    }
    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max = 1;
    rattr.msg_max_size = 2048;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect_funcs, _RESMGR_IO_NFUNCS,
                     &io_funcs);
    io_funcs.read = io_read;
    io_funcs.devctl = io_devctl;
    io_funcs.close_ocb = io_close_ocb;
    iofunc_attr_init(&attr, S_IFCHR | (mode_t)cfg_mode, NULL, NULL);
    if (resmgr_attach(dpp, &rattr, cfg_path, _FTYPE_ANY, 0, &connect_funcs,
                      &io_funcs, &attr) == -1) {
        logmsg(SLOG2_ERROR, "resmgr_attach(%s) failed: %s", cfg_path,
               strerror(errno));
        return 1;
    }
    if (start_timer(dpp) == -1) {
        logmsg(SLOG2_ERROR, "cannot start the timer: %s", strerror(errno));
        return 1;
    }
    if (hw_wd_arm(&hw, cfg_timeout_ms) != 0) {
        return 1;
    }
    last_feed_ms = now_ms();

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    logmsg(SLOG2_INFO,
           "serving %s: mode 0%o, timeout %u ms, tick %u ms, grace %u ms, "
           "%d required%s",
           cfg_path, (unsigned)cfg_mode, (unsigned)cfg_timeout_ms,
           (unsigned)cfg_tick_ms, (unsigned)cfg_grace_ms, nreq,
           cfg_dry_run ? ", dry run" : "");

    dispatch_context_t *ctp = dispatch_context_alloc(dpp);
    if (ctp == NULL) {
        return 1;
    }
    while (!stop_requested) {
        dispatch_context_t *got = dispatch_block(ctp);
        if (got == NULL) {
            if (errno == EINTR) {
                continue;
            }
            logmsg(SLOG2_ERROR, "dispatch_block failed: %s", strerror(errno));
            break;
        }
        dispatch_handler(ctp);
    }
    if (stop_requested && cfg_disarm_on_exit) {
        if (hw_wd_disarm(&hw) == 0) {
            logmsg(SLOG2_NOTICE, "stopped by signal, watchdog disarmed");
        } else {
            logmsg(SLOG2_ERROR,
                   "stopped by signal, but the watchdog could not be disarmed");
        }
    } else {
        logmsg(SLOG2_NOTICE,
               "exiting; the watchdog is left armed and will reset the machine");
    }
    return 0;
}
