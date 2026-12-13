#!/usr/bin/env bash
set -eu -o pipefail
logs="$(realpath ../hv-logs/hardening-559c820)"
printf 'Commit: %s\n' "$(git rev-parse HEAD)"
printf 'Environment: /root/qnx800/qnxsdp-env.sh\n'
grep -E '^Toolchain:|gcc version|^QEMU emulator version|^qnx-sdp80-build' "$logs/build.log"
sed -n '/^+ qcc -V$/,/^+ qcc -Vgcc_ntox86_64 --version$/p' "$logs/build.log" | sed '1d;$d'
grep -E '^cmake version ' "$logs/host-build.log"
printf '\nExact product build commands (fresh detached worktree):\n'
grep -E '^\+ (qcc -V|make -C qnx)' "$logs/build.log"
grep -E '^\+ cmake' "$logs/host-build.log"
printf '\nFixture build commands (wrapper flags only affect fixture binaries):\n'
grep -E '^\+ qcc' "$logs/fixtures.log"
printf '\nPolicy and IFS build commands:\n'
grep -hE '^\+ (secpolcompile|mkifs)' "$logs"/*.log
printf '\nSHA-256 of build logs:\n'
(cd "$logs" && sha256sum build.log host-build.log fixtures.log)
printf '\nSHA-256 of built executables and static libraries (QNX and Linux):\n'
find qnx build -type f \( -executable -o -name '*.a' \) -print0 | sort -z | xargs -0 sha256sum
printf '\nSHA-256 of native verification executables:\n'
sha256sum hv-actions hv-bounds hv-delayed hv-entropy-fault hv-matrix hv-principal hv-token
printf '\nSHA-256 of every generated QEMU IFS and policy source/binary:\n'
sha256sum docs/hardening/a2uid.secpol
find . -maxdepth 1 -type f \( -name '*.ifs' -o -name '*.secpol' -o -name '*.bin' \) \
    -print0 | sort -z | xargs -0 sha256sum
printf '\nSHA-256 of SBOMs:\n'
sha256sum build/a2ui-qnx-sbom.cdx.json build/a2ui-qnx-omitted.cdx.json
