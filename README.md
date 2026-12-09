# deadman

deadman is a watchdog service for QNX 8.0. It feeds the hardware watchdog only while every program that registered with it keeps checking in on time, so one hung program is enough to let the watchdog reset the machine.

**Tested only on QEMU's emulated Intel 6300ESB watchdog (QEMU 11.1.4, QNX SDP 8.0.6 image). It has never been run on real hardware.**

Who it is for: someone building a QNX system where a hung program must end in a reset (the demo uses a program called "motor"), and who does not want a timer thread to keep the watchdog fed while that program is stuck. This repository shows the idea working in an emulator. It is a demonstration, not a product (see Limits).

## What you will see

These are deadmand's own lines, from the real-device run in `docs/evidence/real.txt`:

    deadmand: watchdog armed, timeout about 4000 ms
    deadmand: serving /dev/deadman: mode 0660, timeout 4000 ms, tick 100 ms, grace 5000 ms, 1 required
    deadmand: registered 'motor', interval 200 ms, required
    deadmand: registered 'ui', interval 500 ms
    deadmand: registered 'logger', interval 1000 ms
    deadman: OK, feeding the watchdog                  (first line of the status text)
    logger: hanging now (no more beats)
    deadmand: program 'logger' missed its deadline: STOPPED feeding the watchdog; the machine resets in at most 4000 ms

The guest then restarts. After the restart `deadmand` prints:

    deadmand: the previous reset was caused by the watchdog

The status table after a failure (from the dry run, `docs/evidence/dry.txt`, where no hardware is used):

    deadman: STARVING, 'logger' missed its deadline
    program                          interval_ms  since_beat_ms  state
    motor                                    200            390  OVERDUE
    ui                                       500            453  ok
    logger                                  1000           1312  FAILED

`logger` is blamed because it missed its deadline first. `motor` shows OVERDUE because it stopped beating: its `deadman_beat()` call returned `Operation canceled` once the failure was latched, and the demo workers exit on that error.

## Using it from a program

Sketch (the real code is in `qnx/demo_worker.c`; functions return 0 or a positive errno value, see `include/deadman.h`):

    #include "deadman.h"

    int fd = deadman_open();                    /* opens /dev/deadman */
    deadman_register(fd, "motor", 200, 1);      /* name, interval in ms (1 to 3600000), required */
    for (;;) {
        /* ... one round of work ... */
        deadman_beat(fd);                       /* must come before the interval ends */
    }

`demo_worker` beats three times per interval. Closing the descriptor without `deadman_goodbye()` counts as a failure, and a required program may not say goodbye (`tests/vectors/required_present.dmv`).

## What it does

* `deadmand` is a resource manager at `/dev/deadman`. A program opens it, registers a name and a check-in interval,
  and then calls `deadman_beat()` before the interval runs out (`include/deadman.h`, `qnx/libdeadman.c`).
* `deadmand` feeds the watchdog every `--tick` milliseconds only while the supervisor rules say all is well.
  A failure is latched: after it, the watchdog is never fed again until the machine resets.
* A failure is one of: a program missed its deadline; a program's descriptor closed without a goodbye (for example it
  crashed); a program given with `--require` did not register within the grace time.
* `cat /dev/deadman` prints a text status table. After a reboot `deadmand` logs
  `the previous reset was caused by the watchdog` when the device says so.
* Without `--disarm-on-exit` the watchdog stays armed when `deadmand` stops, so the machine resets. This is intended.
* The device node is created with mode 0660 (root and its group). `--mode OCTAL` changes it.

On x86 the program reads and writes the two PCI configuration registers it needs (16 bits at 0x60, 8 bits at 0x68) by port I/O
(PCI configuration mechanism 1, ports 0xCF8 and 0xCFC), because QEMU's model only reacts to accesses of exactly those widths.
Every write is read back and repeated up to three times, and arming and disarming are reported as failed if the read-back
does not show the new value. `deadmand` programs the watchdog's registers through its memory-mapped region and through direct
port I/O; it does not use the PCI library's configuration-write calls for this on x86 (details in `docs/BUILD-QNX.md`).

Not tested: real 6300ESB silicon, aarch64, VirtualBox, VMware, running `deadmand` as a non-root user, many clients,
several `deadmand` instances, and any launch of the image through `mkqnximage --run`.

## What was run

Everything below was run on 9 December 2026 with the final build, one run each unless the table says otherwise.
The raw serial logs are kept by the author and are not in this repository, because they contain text printed by the
operating system and by firmware. `docs/evidence/` holds excerpts with only the lines printed by this project's own
programs and scripts (plus one marker line of the author where the guest reset). The scripts that produced the runs
are in `qnx/scripts/`; `docs/BUILD-QNX.md` section 3 says how they were started.

| Test (QEMU, emulated 6300ESB) | Result | Evidence |
|---|---|---|
| Gate: device present, `deadmand` finds it, arms it (read back) and disarms it; node mode 0660; malformed messages refused (`test_target`) | all checks passed | `docs/evidence/gate.txt` |
| Real run: three workers check in, then one hangs after 25 s | no reset while all beat; `deadmand` names the hanging one and stops feeding; the guest resets; after the reboot `deadmand` logs the watchdog reset | `docs/evidence/real.txt` |
| `deadmand --disarm-on-exit` stopped with SIGTERM (end of the real run) | disarm confirmed by read-back, machine kept running for the 12 s watched | `docs/evidence/real.txt` |
| `deadmand` killed with `kill -9` while armed | workers report `Bad file descriptor`, no more feeding, the guest resets, watchdog reset logged after reboot | `docs/evidence/kill9.txt` |
| `deadmand` frozen with `kill -STOP` while armed | the guest resets, watchdog reset logged after reboot | `docs/evidence/freeze.txt` |
| Dry run (no hardware): `demo.sh`, crashing worker, worker using `dup()`, forked child holding the descriptor, chunked status read, bad command-line numbers, close-on-exec | as described in `docs/BUILD-QNX.md` | `docs/evidence/dry.txt` |
| Start without the watchdog device | `deadmand` says why, exits with status 1, creates no `/dev/deadman` | `docs/evidence/nodevice.txt` |
| Host tests: 13 scenario files, register sequences against a fake device (including lost and unconfirmed writes), message and number checks, 14 Python tests | pass | `docs/evidence/host-tests.txt` |

The real run was made three times. The first attempt ended early: the 200 ms worker `motor` missed a deadline while the guest was
still starting up, so `deadmand` stopped feeding (the cause was not established; see "Known gaps", deadline judged when
`deadmand` handles the message). The second and third attempts passed; the table uses the third, made with the final
script. The other runs were made once. No timing of a reset was measured.
These tests show behaviour, not speed.

## Quick start

You need your own QNX Software Development Platform 8.0 licence and installation. No QNX file is in this repository.
The steps below are the ones that worked on Windows 11 with SDP 8.0.6 and QEMU 11.1.4 (MSYS2 build); details,
versions and the things found on the way are in `docs/BUILD-QNX.md`.

1. Host tests (a C11 compiler, GNU `make`, and Python 3; the Makefile uses `gcc`, override it with `make CC=...`):

       make test
       python -m unittest discover -s tests

2. Open a shell with the SDP environment (`qnxsdp-env.bat`, or `source qnxsdp-env.sh`) and build into a folder
   outside this repository:

       cd qnx
       make OUT=/path/outside/repo/out

3. Make a QEMU image in another folder, then add the programs to its data partition:

       mkdir img && cd img
       mkqnximage --type=qemu --arch=x86_64 --noprompt --ssh-ident=none --build

   Append to `local/snippets/data_files.custom` (paths are yours), and run the `mkqnximage ... --build` line again:

       [uid=0 gid=0 dperms=755 type=dir] deadman
       [uid=0 gid=0 perms=755] deadman/deadmand = /path/outside/repo/out/deadmand
       [uid=0 gid=0 perms=755] deadman/demo_worker = /path/outside/repo/out/demo_worker
       [uid=0 gid=0 perms=755] deadman/demo.sh = /path/to/this/repo/qnx/demo.sh

4. Start QEMU with the watchdog device, from the `img` folder (on Windows, put it on one line or replace `\`
   by your shell's line continuation):

       qemu-system-x86_64 -smp 2 -cpu max -m 1G \
         -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 \
         -netdev user,id=net0 -device virtio-net-pci,netdev=net0 \
         -object rng-builtin,id=rng0 -device virtio-rng-pci,rng=rng0 \
         -nographic -kernel output/ifs.bin \
         -device i6300esb -action watchdog=reset

   `-nographic` shows the guest serial console in your terminal. Stop QEMU yourself (Ctrl-A then X).

5. In the guest, as root, at the shell prompt that appears after "Startup complete":

       cd /data/deadman
       ./demo.sh --dry-run     # no hardware; the end is only logged
       ./demo.sh               # real device: the machine resets at the end

   `demo.sh` starts `deadmand` and three demo workers; one of them hangs after 6 seconds. After the reset the
   guest starts again and shows a new shell prompt; run `cd /data/deadman`, then `./deadmand --disarm-on-exit &` and look at its first lines
   (`the previous reset was caused by the watchdog`), or `slog2info | grep deadmand`. That `deadmand`
   arms the watchdog again; `kill %1` (SIGTERM) disarms it.

   By hand:

       ./deadmand --timeout 4000 --tick 100 --grace 5000 --require motor &
       ./demo_worker motor 200 --required &
       ./demo_worker logger 1000 --hang-after 6 &
       cat /dev/deadman

`deadmand` options: `--dry-run --timeout MS --tick MS --grace MS --require NAME --path PATH --mode OCTAL --disarm-on-exit`.
Numbers must be whole and in range (a bad value ends the program with status 2). `--timeout` must be at least 4 times `--tick`.

## Layout

| Path | Content |
|---|---|
| `core/` | supervision rules, 6300ESB register sequences, message and number checks, status text; plain C11, no OS calls |
| `qnx/` | resource manager `deadmand.c`, PCI and register glue, client library, demo worker, `test_target.c` (checks on the target), `demo.sh`, Makefile for `qcc` |
| `qnx/scripts/` | the shell scripts that produced the QEMU runs |
| `include/` | headers, including the client interface `deadman.h` |
| `model/`, `tests/` | Python model of the rules; C and Python tests; scenario files in `tests/vectors` (the specification both must satisfy) |
| `docs/BUILD-QNX.md` | versions, build and run steps, findings, known gaps, what was not verified |
| `docs/API-SOURCES.md` | which QNX calls were checked against which documentation page |
| `docs/evidence/` | excerpts of the QEMU runs and of the host tests |

## Limits

This is a demonstration project. It is not safety certified and must not be relied on to protect people or
equipment. Use of the QNX SDP is under your own QNX licence terms.

Known gaps (list in `docs/BUILD-QNX.md`, "Known gaps"): the port I/O to 0xCF8 and 0xCFC is not locked against other
users of those ports (a write that lands in another device before it is noticed cannot be undone); a deadline is judged
when `deadmand` handles the message, so a long stall of `deadmand` can blame a client that beat in time; a reset caused
by a failing program repeats after every restart because nothing limits it; the client descriptor is shared by a
forked child that does not exec.

Licence: MIT (see `LICENSE`).
