# Linode build strategy: what runs where (decided 2026-11-28)

Instance: 4 vCPU, 7 GB RAM, 140 GB free. Ubuntu 24.04, SDP 8.0, QEMU.

## On Linode (proven)

- QNX cross builds (`make -f qnx/Makefile.qnx`, incl. all cross tests).
- QEMU x86_64 TCG boots + serial verdict verification.
- Linux native builds + full ctest (incl. ASan-capable).
- Vehicle-stack simulation: vcan (`can_bridge`), vsomeip stub services.
- Python interop tests against native daemons.

## Not on Linode

- Custom AAOS/AOSP builds: needs ~16 GB RAM + 250–400 GB disk and 6–12 h;
  the instance has 7 GB / 140 GB. And nothing needs it: the record harness
  runs on downloaded emulator images + gradle APK installs, and `carState`
  injection already drives the real car service. Revisit only if a custom
  VHAL, CarService change, or SELinux policy becomes necessary.
- AGL Yocto images: borderline disk, 8–12 h builds, near-zero marginal
  value — the portable code is userspace POSIX already proven on Ubuntu.
  The AGL story needs guest-SDK bindings, not an image build.
- Gradle APK builds: feasible (JDK + cmdline-tools install) but the Mac
  builds incrementally in seconds; offload only if the Mac saturates.

## Split of duties

Mac (this machine): emulator records, gradle modules, sizzle renders,
TTS/STT fixtures (ElevenLabs budget lives here). Linode: everything QNX,
everything Linux-native, all vehicle-bus simulation. Sync via rsync
(excluding `.git/`, `build*/`, `.env`, demo media); the Linode tree is not
a git checkout, so history never diverges there.
