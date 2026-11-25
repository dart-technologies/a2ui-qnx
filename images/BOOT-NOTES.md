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

- `-kernel ifs.bin`: hangs at "Booting from ROM" — the IFS is not multiboot.
- BIOS disk boot: reaches `QNX v1.2d Boot Loader: qnx_sdp.ifs ...` and hangs —
  VERIFIED HANG (13-minute soak 2026-11-25, VGA frame identical, serial empty,
  CPU pegged). Not slow PIO. Next: small-IFS + `ipl-diskpc2` prepend, or
  `dinit`-assembled disk.
- UEFI (`-bios OVMF.fd`): OVMF runs and serial works, but the disk has no ESP
  (MBR layout), so there is nothing to load. Proves the serial path is fine.
- `mkqnximage --run` needs `brctl`/bridge networking (absent on this host);
  use direct `qemu-system-x86_64` with `-netdev user` instead.

## Next

First QNX shell prompt (Week-0 exit). If the soak shows a hang, next avenues:
small-IFS + `ipl-diskpc2` prepend, or `dinit`-based disk assembly.
