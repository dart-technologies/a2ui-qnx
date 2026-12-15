# Boot notes (QNX 8.0 on QEMU x86_64, TCG — no KVM on this host)

Verified 2026-11-25 on the sprint build host unless marked OPEN.

## Toolchain

- SDP 8.0 (`com.qnx.qnx800` 8.0.0.00141) installs headless via
  `scripts/provision-qnx-host.sh`; `qcc` 12.2.0 verified working.
- Base target userland is minimal: **no `reopen`, `ls`, `uname`, or `tinit`**
  anywhere under `target/qnx/x86_64` — although the shipped `mkifs` doc example
  still uses `reopen /dev/ser1`. Replacement: `on -t /dev/ser1 sh`
  (`on -t tty` is in the shipped syntax). `pidin` is the in-image inspector.
- `devc-ser8250` with no port args defaults to COM1 (3f8,4) + COM2 (2f8,3) on
  x86 (per shipped docs); `[type=link] /dev/console = /dev/ser1` for console apps.

## Images

- `x86_64-qemu.bld` builds clean with `mkifs` (1.3 MB IFS).
- `mkqnximage --type=qemu --build` works headless; produces a 150 MB MBR disk
  (`disk-qemu`, QNX b1/b2/b3 partitions, bootable flag set) + 11 MB `ifs.bin`.
- Raw mkifs output has no MBR signature (`55 AA` absent at offset 510): it is
  not directly BIOS-bootable.

## Boot attempts

- **Multiboot `-kernel` (THE PATH, verified 2026-11-25):**
  `[virtual=x86_64,multiboot]` + `startup-x86 -D 8250`, booted with
  `qemu-system-x86_64 -cpu max -smp 1 -display none -kernel x86_64-qemu.ifs
  -serial file:...` reaches a `#` shell in ~1 minute under TCG.
  Transcript: `boot-transcript.txt`. (Per QNX "From The Board Up #2";
  `-cpu max` matters.)
- `-kernel` of a `[virtual=x86_64,bios]` IFS: hangs at "Booting from ROM" —
  a bios-attribute IFS is not multiboot.
- BIOS disk boot of the `mkqnximage` disk: reaches `QNX v1.2d Boot Loader:
  qnx_sdp.ifs ...` and hangs — VERIFIED HANG (13-minute soak, VGA identical,
  serial empty). Parked; the multiboot path made it moot.
- UEFI (`-bios OVMF.fd`): OVMF runs and serial works, but the disk has no ESP
  (MBR layout), so there is nothing to load. Proved the serial path early.
- `mkqnximage --run` needs `brctl`/bridge networking (absent on this host);
  use direct `qemu-system-x86_64` with `-netdev user` instead.

## Spawn debugging cheatsheet

- Error 83 = `ELIBACC` ("Can't access shared library", errno.h). Fix: the
  runtime linker MUST be at `/usr/lib/ldqnx-64.so.2` in the image
  (`/usr/lib/ldqnx-64.so.2=ldqnx-64.so.2` in the buildfile, per mkifs docs),
  plus every `NEEDED` lib (`libgcc_s.so.1` for all, `libsecpol.so.1` for the
  serial driver). Verify with `dumpifs`.
- `on` wants the absolute binary path (`/proc/boot/sh`, not a PATH lookup).

## resmgr lessons (all observed, all in `qnx/resmgr_frontend.cc`)

- The reply STATUS carries the byte count for both `_IO_READ` and `_IO_WRITE`:
  `MsgReply(rcvid, EOK, data, n)` delivers n bytes but the client sees 0.
  Use `MsgReply(rcvid, count, ...)` instead.
- `iofunc_*_verify` reports EOK but zeroes `nbytes` on this char device; take
  the count from `msg->i.nbytes` (capped) instead.
- The write advances the OCB offset, so a fresh reply must reset it to zero
  before the first read or every read hits EOF.

## Next

Week 0 exit: DONE (shell prompt + transcript). Week 1: `core/` C++ port with
host-side `ctest`, then cross-compile the first QNX binary with
`qcc -Vgcc_ntox86_64` and run it in this image.

## Platform findings (observed on the minimal image)

## `rename()` does not advance on `/dev/shmem`

Verdict-log rotation was first implemented as a rename chain
(`path` → `path.1` → `path.2`). On Linux and macOS hosts the chain
works; on the QEMU guest the rotated generations never appear and the
live file keeps growing (observed via `test_verdict_log` under
`scripts/qnx-itest.py`: rotation assertions failed while the same
binary passed on host).

`open` / `read` / `write` / `unlink` / `ftruncate` on the same
filesystem all work (the live log and the `keep=1` truncate path prove
it). Rotation therefore shifts backups by copy and truncates the live
file in place, which also keeps the live inode stable across rotations.
See `ports/verdict_log.cc` (`copyBackup`, `rotateLocked`) and the
rotation contract in `ports/verdict_log.h`. Do not convert the shift
back to `rename()` without re-running the verdict suite on the guest.

## `mkdtemp` fails `ENOSYS` on the minimal guest

`test_verdict_log`'s `mkdtempProbeForBootNotes` prints
`mkdtemp errno=89` on the QEMU guest (read from the itest serial log,
2026-12-09) and stays silent on host/macOS/Linux. QNX errno 89 is
`ENOSYS`, confirmed in `qnx800/target/qnx/usr/include/errno.h`.

Conclusion, as expected: `/tmp` on this image is the shmem filesystem,
which creates files and does not create directories. The rotation tests
therefore use pid-unique flat files instead of `mkdtemp` dirs. No temp
redesign on Linux: the `mkdtemp` callers (`ports/linux/signal_post.cc`,
the Python SDK) never run in the minimal guest — the UDS suites that
would exercise them stay off-image for lack of `io-sock`.
