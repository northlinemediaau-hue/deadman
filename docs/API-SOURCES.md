# QNX API sources

Base: https://www.qnx.com/developers/docs/8.0/ . Pages read on 8 December 2026 with a plain
fetch (no browser control). Only function names, headers and libraries are noted here, in the author's own words.
No QNX text, signature listing or code is copied; see the pages for the exact declarations.
The code was compiled against the SDP 8.0.6 headers on 8 and 9 December 2026; the corrections found that way are listed at the end.
The 9 December hardening pass (see `BUILD-QNX.md`) added the calls listed under "Added on 9 December".

## Checked against the page named

| API | Page | What was checked |
|---|---|---|
| `pci_device_find`, `pci_device_attach`, `pci_device_read_ba`, `pci_device_map_as` (types only) | com.qnx.doc.pci_server/topic/ (one page per call) | names, header `<pci/pci.h>`, library `-lpci`, the "default" attach flag |
| `pci_device_cfg_rd8/16/32`, `pci_device_cfg_wr8/16/32` | com.qnx.doc.pci_server/topic/pci_device_cfg_rd.html and `pci_device_cfg_wr.html` | names; the first-argument type needed correcting after compiling (see below) |
| `mmap_device_memory` | com.qnx.doc.neutrino.lib_ref/topic/m/mmap_device_memory.html | name, no-cache flag, needs the ability `PROCMGR_AID_MEM_PHYS` |
| `devctl` and the `__DIOT`, `__DIOF`, `__DION` command macros | com.qnx.doc.neutrino.lib_ref/topic/d/devctl.html | return convention (0 or an errno value), size limit, what the default handler covers |
| `resmgr_attach`, `resmgr_attr_t`, `resmgr_io_funcs_t`, `iofunc_attr_init` | com.qnx.doc.neutrino.lib_ref/topic/r/ and `i/` | names, include order (`<sys/iofunc.h>` before `<sys/resmgr.h>`), the handler slots used (`read`, `devctl`, `close_ocb`) |
| `pulse_attach`, `message_connect`, `SIGEV_PULSE_INIT` | com.qnx.doc.neutrino.lib_ref/topic/p/, `m/`, `s/sigevent.html` | names, flags used, `<sys/siginfo.h>` |
| `slog2f`, `slog2_register` | com.qnx.doc.neutrino.lib_ref/topic/s/ | names, `<sys/slog2.h>`, `-lslog2` |
| `mkqnximage` options for QEMU, and its `local/snippets` hooks | com.qnx.doc.neutrino.utilities/topic/m/mkqnximage.html | option names; default users |

## Not checked against a page (written from convention, then compiled and run)

These compiled with the SDP 8.0.6 headers and worked at run time in QEMU (logs in `BUILD-QNX.md`):
`iofunc_func_init` with `_RESMGR_CONNECT_NFUNCS` and `_RESMGR_IO_NFUNCS`; `dispatch_create`, `dispatch_context_alloc`,
`dispatch_block`, `dispatch_handler`; the devctl message macros used in `deadmand.c` (`_DEVCTL_DATA`, `_RESMGR_PTR`);
the read helpers (`iofunc_read_verify`, `_IO_SET_READ_NBYTES`, `SETIOV`, `_RESMGR_NPARTS`); `_FTYPE_ANY`;
`timer_create` and `timer_settime` with `CLOCK_MONOTONIC`; the flag set `-std=c11 -D_QNX_SOURCE`; the image file name
`output/disk-qemu.vmdk`.

## Added on 9 December 2026 (compiled with the SDP 8.0.6 headers and run in QEMU, no page was fetched again)

- Port I/O helpers from `<hw/inout.h>` (`in8`, `in16`, `in32`, `out8`, `out16`, `out32`): used for PCI configuration
  reads as well as writes now. They need the I/O privilege that `ThreadCtl` already requests.
- The number of bytes that really arrived with a message is read from the receive information in the resource manager
  context (`ctp->info`), and the devctl message header type from `<sys/iomsg.h>`. `test_target.c` builds such a message
  by hand and sends it with `MsgSend`.
- `O_CLOEXEC` in `open()` (`qnx/libdeadman.c`), and `stat()` for the node permission bits (`qnx/test_target.c`).
- The length field of the devctl message header is unsigned in the SDP 8.0.6 header. The review that preceded this
  pass assumed a signed field; the real gap was that the field was never compared with the bytes received.

## Still not confirmed

- That the devctl command numbers `0x5d01` to `0x5d04` in `_DCMD_MISC` do not collide with a QNX driver.
- `pci_device_detach` and `munmap_device_memory` (cleanup calls): compiled, but the failure paths that call them (`hw_wd_close`) were not run.
- Writing the PCI command register: a failure of `pci_device_write_cmd` is now logged as a warning. No warning appeared in the
  logged runs, so the call was accepted or not needed there; the memory decoding bit was not read back.
- How a non-root process gets `PROCMGR_AID_MEM_PHYS` and `PROCMGR_AID_IO`. `procmgr_ability` is not called; the code
  relies on running as root.
- The QEMU options (`-device i6300esb`, `-action watchdog=reset`) are QEMU options, not QNX pages; they are
  the ones used in the logged runs.

## Corrections after compiling and running on SDP 8.0.6 (8 December 2026)

- `pci_device_cfg_rd8/16/32` take a `pci_bdf_t`; `pci_device_cfg_wr*` take a `pci_devhdl_t`. The code now keeps both.
- The command register has its own calls: `pci_device_read_cmd` (takes the bdf) and `pci_device_write_cmd` (takes the handle).
- `size_t` needs `<stddef.h>` in the glue header.
- An early assumption that no port I/O privilege was needed was wrong: the PCI library calls need `ThreadCtl(_NTO_TCTL_IO, 0)`
  (root, or the ability `PROCMGR_AID_IO`). Without it the first PCI library call after `pci_device_find` ended the process with SIGSEGV.
- `SETIOV` needs a non-const pointer.
- On QEMU 11.1.4 the 6300ESB model only reacted to configuration writes of the exact width (16 bit at 0x60,
  8 bit at 0x68) made by port I/O; the library writes did not start the timer. See `BUILD-QNX.md`.
- `close_ocb` is called when a client dies, including when it used `dup()`; it is NOT called while a forked
  child still holds the descriptor.
