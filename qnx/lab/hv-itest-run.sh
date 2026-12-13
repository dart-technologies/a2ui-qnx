#!/usr/bin/env bash
set -ex
source /root/qnx800/qnxsdp-env.sh
git rev-parse HEAD
secpolcompile -o hv-lab.bin docs/hardening/a2uid.secpol hv-lab.secpol
mkifs -v hv-itest.bld hv-itest.ifs
sha256sum hv-itest.ifs hv-lab.bin qnx/a2uid-hardened
export PATH="$PWD/hv-bin:$PATH"
export HV_SERIAL_LOG="$(realpath ../hv-logs/hardening-559c820)/qemu-serial.log"
timeout 300s python3 -u scripts/qnx-itest.py hv-itest.ifs --endpoint
grep -aFx $"W1_BOOT_EXIT:0"$'\r' "$HV_SERIAL_LOG"
