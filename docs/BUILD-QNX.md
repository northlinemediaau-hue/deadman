# Building and running deadman on QNX 8.0

Everything marked VERIFIED was run on 8 and 9 December 2026 on the author's Windows 11 PC. The final build and all QEMU runs
named below are from 9 December. The raw logs are kept outside this repository, because they contain output of QNX software
and of firmware; `docs/evidence/` holds excerpts with only this project's own lines. Anything not marked VERIFIED was not run.

## Versions (all VERIFIED to be what was used)

| Item | Value |
|---|---|
| QNX | Software Development Platform 8.0.6 |
| Host | Windows 11 Pro, standard user (no administrator rights) |
| Toolchain | `qcc -Vgcc_ntox86_64`, gcc 12.2.0 (`x86_64-pc-nto-qnx8.0.0`) from the SDP, flags `-std=c11 -Wall -Wextra -D_QNX_SOURCE` |
| Target | QEMU 11.1.4 (MSYS2 build, software emulation TCG, no acceleration), x86_64, `-cpu max -smp 2 -m 1G` |
| Image | made with the SDP's `mkqnximage --type=qemu --arch=x86_64` |
| Watchdog | QEMU `-device i6300esb -action watchdog=reset` (PCI 8086:25ab) |

## 0. Host tests (no QNX needed) - VERIFIED

    make test
    python -m unittest discover -s tests

`make test` needs GNU `make` and `gcc` on the PATH (on Windows: the MSYS2 `usr/bin` and `ucrt64/bin` folders). It runs the
13 scenario files, the register-sequence tests (against a fake device that can lose writes, return nothing on reads, or ignore a
disarm), the message, number and status tests, all with `-std=c11 -Wall -Wextra -Werror`. The Python tests run the same
scenario files against the model.

## 1. Environment (Windows) - VERIFIED

Run the SDP's `qnxsdp-env.bat` in a `cmd` window, then use `qcc`, `make` and `mkqnximage` from that window.
On Linux or macOS: `source <sdp>/qnxsdp-env.sh`. If GNU make reports a temp-file error under `C:\WINDOWS`,
set `TMP`, `TEMP` and `TMPDIR` to a folder you own (this was needed here). In a `.bat` file, start `mkqnximage` with `call`.

## 2. Build - VERIFIED (0 warnings, 0 errors)

    cd qnx
    make OUT=<folder outside the repository>/out

This runs exactly:

    qcc -Vgcc_ntox86_64 -std=c11 -Wall -Wextra -D_QNX_SOURCE -I../include deadmand.c hw_i6300esb_qnx.c ../core/dm_i6300esb.c ../core/dm_supervisor.c ../core/dm_proto.c ../core/dm_status.c -o <OUT>/deadmand -lpci -lslog2
    qcc -Vgcc_ntox86_64 -std=c11 -Wall -Wextra -D_QNX_SOURCE -I../include demo_worker.c libdeadman.c ../core/dm_proto.c -o <OUT>/demo_worker
    qcc -Vgcc_ntox86_64 -std=c11 -Wall -Wextra -D_QNX_SOURCE -I../include test_target.c libdeadman.c -o <OUT>/test_target

Do not build into the repository: the binaries are linked against QNX libraries and must not be
published. `make VARIANT=gcc_ntoaarch64le` is UNVERIFIED (not tried).

## 3. Make the QNX image - VERIFIED

Work in a folder outside the repository. `mkqnximage` is officially supported for QEMU on Ubuntu hosts only,
but on this Windows PC it built the image (it uses the bash and tools shipped in the SDP):

    mkdir img && cd img
    mkqnximage --type=qemu --arch=x86_64 --noprompt --ssh-ident=none --build

(`--ssh-ident=none` stops it creating an ssh key in your profile. Run it with stdin from NUL so that no
prompt can wait for input.) It produced `output/disk-qemu` (+ `disk-qemu.vmdk`) and `output/ifs.bin`.

To put the programs on the data partition (mounted at `/data`), append lines to `local/snippets/data_files.custom`
(do it after the first build has created `local/`):

    [uid=0 gid=0 dperms=755 type=dir] deadman
    [uid=0 gid=0 perms=755] deadman/deadmand = <OUT>/deadmand
    [uid=0 gid=0 perms=755] deadman/demo_worker = <OUT>/demo_worker
    [uid=0 gid=0 perms=755] deadman/demo.sh = <repo>/qnx/demo.sh

then run the same `mkqnximage ... --build` again. This is the minimum for the quick start in the README (it was run as
written, see section 6).

The logged runs also put `test_target`, `scripts/common.sh` and one of the scripts in `qnx/scripts/` (as `autorun.sh`) on the
data partition the same way, and started the script automatically at the end of boot by adding the line
`[ -f /data/deadman/autorun.sh ] && ksh /data/deadman/autorun.sh &` to `local/snippets/post_start.custom`. The script's output
goes to the serial console, which was written to a file. The image was rebuilt before every run so that every run started
from a fresh data partition.

## 4. Start QEMU headless - VERIFIED

`mkqnximage --run` needs Linux networking tools, so QEMU is started by hand. The line below is derived from
what the SDP's `runimage` script builds, with user-mode networking and the watchdog added. Run it from the
`img` folder:

    qemu-system-x86_64 -smp 2 -cpu max -m 1G ^
      -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 ^
      -netdev user,id=net0 -device virtio-net-pci,netdev=net0 ^
      -object rng-builtin,id=rng0 -device virtio-rng-pci,rng=rng0 ^
      -nographic -display none -kernel output/ifs.bin -serial file:boot.log -monitor none ^
      -device i6300esb -action watchdog=reset

(`rng-random` from the SDP script does not exist in the Windows build of QEMU; `rng-builtin` replaces it.)
Kill QEMU yourself when done; a QNX guest does not exit. The shell that appears on the serial line is a root shell
(`ksh`). The logged runs used this form (serial console to a file, no window). The README form (`-nographic`, console on
stdio, no `-serial`/`-monitor` options) was also run, see section 6.

## 5. Run (on the target, as root) - VERIFIED in QEMU

    cd /data/deadman
    ./demo.sh --dry-run        # no hardware; ends with a logged message
    ./demo.sh                  # real watchdog: the machine resets at the end

By hand:

    ./deadmand --timeout 4000 --tick 100 --grace 5000 --require motor &
    ./demo_worker motor 200 --required &
    ./demo_worker logger 1000 --hang-after 6 &
    cat /dev/deadman
    slog2info | grep deadman

The scripts in `qnx/scripts/` are what produced the QEMU runs:

| Script | Run | Boots |
|---|---|---|
| `gate.sh` | device present; `deadmand` arms (read back) and disarms; node mode; `test_target`; SIGTERM disarm | 1 |
| `real.sh` | three workers, hang after 25 s, reset, reset cause after reboot, disarm on exit | 2 |
| `dry.sh` | T1 `demo.sh --dry-run`, T2 crash, T3 `dup()`, T4 forked child, T5 chunked read, T6 `test_target` with `--mode 0600`, T7 bad command-line numbers, T8 child that execs | 1 |
| `kill9.sh` | `kill -9` of `deadmand` while armed | 2 |
| `freeze.sh` | `kill -STOP` of `deadmand` while armed | 2 |
| `nodevice.sh` | QEMU started without `-device i6300esb` | 1 |

Results (all VERIFIED on 9 December 2026; excerpts in `docs/evidence/`):

* gate (`gate.txt`): the device 8086/25ab is on the PCI bus; `deadmand` found it, armed it (the arming includes a read-back
  of both configuration writes) and, on SIGTERM with `--disarm-on-exit`, reported the disarm only after the read-back showed it.
  `test_target` passed all 12 checks: node mode 0660 with no access for others, five malformed messages refused with
  `EINVAL` (register message whose length field claims more than was sent, header only, claim of 4 GB, one byte short; state
  request with a too small buffer), nothing registered by them, a hand-made correct message accepted, an ordinary client
  still works.
* real (`real.txt`): all three workers beating, four status checks all OK, no reset. Then one hangs: `deadmand` names it and
  stops feeding, the guest resets (the serial log shows the firmware banner again), after the reboot `deadmand` logs
  `the previous reset was caused by the watchdog` and the system log has the line. `deadmand --disarm-on-exit` stopped with
  SIGTERM disarms the device and the machine kept running for the 12 s watched.
* kill9 (`kill9.txt`): `deadmand` killed with `kill -9` while armed, no `--disarm-on-exit`: the three workers print
  `beat failed: Bad file descriptor`, nothing feeds the device, the guest resets, and after the reboot `deadmand` logs the
  watchdog reset.
* freeze (`freeze.txt`): `deadmand` frozen with `kill -STOP`: `pidin` shows it `STOPPED`, the guest resets, watchdog reset
  logged after the reboot.
* dry (`dry.txt`): a worker that aborts is seen at once through the closed descriptor, also when it had used `dup()` (T3).
  If a forked child still holds the descriptor, the close is not seen and the missed deadline catches the failure instead (T4,
  `--child`). If the child execs another program, the descriptor is close-on-exec, so the close is seen at once (T8,
  `--exec-child`). The status read in 16 byte chunks gives one consistent text (T5). All eight bad command lines of T7
  end with status 2, none is accepted. The dry run reports when the watchdog would have expired (T1).
* nodevice (`nodevice.txt`): without the device `deadmand` logs why, exits with status 1 and creates no `/dev/deadman`.

A first attempt of the real run ended early: the worker `motor` (interval 200 ms) missed its deadline while the guest was still
starting, so `deadmand` stopped feeding. Cause not established; it is the effect described under "Known gaps", item 3.
The raw logs of that attempt and of earlier versions of the scripts are kept with the others and were not used as evidence.

## 6. The README quick start, run as written - VERIFIED 9 December 2026

On a clean copy of the repository, in a fresh image folder: step 1 (`make test`, `python -m unittest ...`), step 2 (`make OUT=...`),
step 3 (`mkqnximage`, append the four lines, `mkqnximage` again) and step 4 (the QEMU command of the README, with the console on
stdio, driven by a small script that typed the commands of step 5 into it). The outcome of each step is in
`V2-REPORT.md`; where the README did not match, the README was changed.

## Things found while running on QNX (and fixed)

1. **I/O privilege.** The PCI library calls need I/O privilege. Without it the first call after `pci_device_find`
   ended the process with `SIGSEGV`. `deadmand` now calls `ThreadCtl(_NTO_TCTL_IO, 0)` first; this needs root or
   the `PROCMGR_AID_IO` ability. Not tested: running as a non-root user with abilities.
2. **First argument of the config calls.** `pci_device_cfg_rd8/16/32` take a `pci_bdf_t`; `pci_device_cfg_wr*` take
   the `pci_devhdl_t`. The command register is read and written with `pci_device_read_cmd` / `pci_device_write_cmd`
   (the generic calls only cover offsets 0x40 and up).
3. **QEMU's 6300ESB model needs exact-width configuration accesses.** Arming through `pci_device_cfg_wr16(0x60)` and
   `pci_device_cfg_wr8(0x68)` left the device in a state where the timer never expired (tested with a 0.2 s timeout and three
   register access widths, also with `-action watchdog=shutdown`: nothing happened; three early runs, logs kept by the author).
   Writing the same values by port I/O (`0xCF8`/`0xCFC`, a 16 bit write to 0x60, an 8 bit write to 0x68) made the guest
   reset. Reading QEMU's source shows that it reacts only to those exact access lengths. A read through the library also did
   not show the values written by port I/O. Where the access width differs on the library path was not found, and the fault may
   be in how the calls were used here. On x86 `deadmand` now reads and writes these two registers by port I/O and reads every
   write back (since 9 December). Real 6300ESB silicon was never tested.
4. **Status read in chunks.** The text is now a snapshot taken when a read starts at offset 0, per open
   descriptor, so `dd bs=16 if=/dev/deadman` gives one consistent text.

## Changes of 9 December 2026 (hardening pass)

| Finding | Change | Test |
|---|---|---|
| H1 unlocked port I/O | every configuration write is read back and repeated up to 3 times; failure to confirm stops arming (`esb_cfg_write_checked`, `core/dm_i6300esb.c`; `qnx/hw_i6300esb_qnx.c`). The missing lock itself is NOT fixed (see Known gaps) | host: lost writes repaired, all writes lost gives -3 and starts nothing; QEMU: arming and disarming confirmed (gate, real) |
| M1 reads by library, writes by port I/O | x86 reads use the same port I/O path; arming and disarm are verified; `deadmand` logs "disarmed" only if confirmed | host: blind reads give -3, ignored disarm gives -1; QEMU: gate, real |
| M2 world writable node | mode 0660 by default, `--mode OCTAL` | `test_target` checks the mode (0660 in gate, 0600 in dry T6) |
| M3 message length trusted | the register payload must really have arrived (`dm_proto_payload_ok`, bytes received taken from the receive information). The review assumed a signed length field; in the SDP 8.0.6 header it is unsigned, so the real gap was the missing comparison | host: 10 length cases; QEMU: `test_target` sends 5 malformed messages by hand |
| M4 command-line numbers | whole numbers only, range checked (`dm_parse_u32`), 4x rule in 64 bits (`dm_timing_ok`) | host: 24 cases; QEMU: dry T7, 8 bad command lines |
| L1 interval bound | 1 to 3600000 ms (`DM_INTERVAL_MAX`), in core, protocol check and Python model | host: new scenario file `interval_limit.dmv`, proto test |
| L2 unchecked returns | failure of `pci_device_write_cmd` and a recorded library write error are logged | not reachable in the logged runs (no failure occurred) |
| L3 close-on-exec | `O_CLOEXEC` in `deadman_open_path` | dry T8: a parent that crashes after its child exec'd another program is seen at once |
| L6 device absent | no code change | `nodevice.sh` run |
| L7 test gaps | scenario `table_full.dmv` (33rd client, reuse of a freed slot) | host |

## deadmand options

    --dry-run  --timeout MS  --tick MS  --grace MS  --require NAME  --path PATH  --mode OCTAL  --disarm-on-exit

Numbers are whole decimal numbers (`--mode` octal) in range; anything else prints the reason and the usage and ends with
status 2. `--timeout` must be at least 4 times `--tick`. Without `--disarm-on-exit` the watchdog stays armed when
`deadmand` is killed or exits, so the machine resets: that is intended.

## Known gaps

1. The port I/O to 0xCF8 and 0xCFC (`qnx/hw_i6300esb_qnx.c`, `cfg_select`) is two separate accesses and is not locked against
   other users of these ports. The read-back and retry notice a disturbed access, but a write that lands in another device
   before it is noticed cannot be undone. It also assumes configuration mechanism 1 and ignores the PCI segment. A full fix
   needs a system-wide lock owned by the PCI service.
2. Nothing proves that the timer runs except a reset. The arming is confirmed by reading the registers back, not by
   observing the countdown.
3. A deadline is judged when `deadmand` handles the message, not when the client sent it. A long stall of `deadmand`
   (the program does not set its own priority) can blame a client that beat in time. The watchdog still resets the machine.
   Clients should beat at about a third of their interval, as `demo_worker` does.
4. A forked child that does not exec still shares the client descriptor and hides a crash of its parent
   (`demo_worker --child`); only the deadline then catches it.
5. After a reset, a program that fails again causes the next reset, and nothing limits the loop.
6. The non-x86 configuration path (PCI library writes) is not compiled on x86 and was never run.
7. Nobody but root was tried: the device node is now 0660, but no non-root client or ability setup was tested.
8. Any client that can open the node can register, beat and read the status; there is no further trust model.

## Not verified

* aarch64, VirtualBox, VMware, real hardware, the real Intel chip.
* Running `deadmand` as a non-root user with abilities granted by a security policy.
* A `mkqnximage --run` launch (needs Linux tools).
* A restart of `deadmand` by a supervisor after it died (nothing in this project restarts it; the reset comes first).
* Behaviour with many clients or with several `deadmand` instances.

## Licence note

No QNX files, images or binaries are in this repository. Build products and logs stay outside it.
