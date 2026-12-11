#!/usr/bin/env bash
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
# Usage: scripts/botopia-qnx-baseline.sh [empty-output-dir]
# Builds the current Git HEAD in a detached source snapshot outside the checkout.
set -euo pipefail

if (( $# > 1 )) || [[ $# == 1 && -z $1 ]]; then
    printf 'Usage: %s [empty-output-dir]\n' "$0" >&2
    exit 2
fi

repo=$(git -C "$(dirname -- "${BASH_SOURCE[0]}")" rev-parse --show-toplevel)
if (( $# )); then
    out=$(realpath -m -- "$1")
else
    out=$(realpath -m -- "${TMPDIR:-/tmp}")
fi
case "$out/" in
    "$repo/"*)
        printf 'Output directory must be outside the checkout: %s\n' "$out" >&2
        exit 2
        ;;
esac
if (( $# )); then
    mkdir -p -- "$out"
else
    out=$(mktemp -d "$out/botopia-qnx-baseline.XXXXXX")
fi
if [[ -n $(find "$out" -mindepth 1 -maxdepth 1 -print -quit) ]]; then
    printf 'Baseline output must be empty: %s\n' "$out" >&2
    exit 2
fi

report="$out/baseline.txt"
qnx_src="$out/qnx-src"
linux_build="$out/build-linux"
note() { printf '%s\n' "$*" | tee -a "$report"; }
finish() {
    if (( $1 )); then
        note "result=FAIL ($stage; exit $1)"
    fi
}
stage='host and toolchain (see host.log)'
trap 'finish "$?"' EXIT

head=$(git -C "$repo" rev-parse HEAD)
branch=$(git -C "$repo" branch --show-current)
status=$(git -C "$repo" status --porcelain)
dirty=no
if [[ -n $status ]]; then
    dirty=yes
fi
note "repo=$head branch=${branch:-detached} dirty=$dirty"
note "logs=$out"
{
    uname -a
    nproc
    free -h
    df -h "$out"
    cmake --version
    g++ --version
    qemu-system-x86_64 --version
    python3 --version
    printf '\nGit status (porcelain):\n%s\n' "$status"
} > "$out/host.log" 2>&1

stage='source snapshot (see snapshot.log)'
{
    mkdir -- "$qnx_src"
    git -C "$repo" archive "$head" | tar -xf - -C "$qnx_src"
} > "$out/snapshot.log" 2>&1

stage='portable Linux build and tests (see linux.log)'
{
    cmake -S "$qnx_src" -B "$linux_build"
    cmake --build "$linux_build" -j"$(nproc)"
    ctest --test-dir "$linux_build" --output-on-failure
} > "$out/linux.log" 2>&1
linux_result=$(grep 'tests passed' "$out/linux.log")
note "Linux build and tests: PASS ($linux_result)"

stage='QNX cross-build and image (see qnx-build.log)'
(
    sdp_env=${QNX_SDP_ENV:-/root/qnx800/qnxsdp-env.sh}
    # shellcheck source=/dev/null
    source "$sdp_env"
    qcc -V
    cd -- "$qnx_src/qnx"
    make -f Makefile.qnx all tests image
) > "$out/qnx-build.log" 2>&1
note 'QNX cross-build and image: PASS'

stage='QEMU integration and endpoint (see qnx-itest.log)'
python3 "$repo/scripts/qnx-itest.py" "$qnx_src/images/x86_64-qemu.ifs" --endpoint \
    > "$out/qnx-itest.log" 2>&1
qemu_result=$(grep '^QNX-ITEST ' "$out/qnx-itest.log")
endpoint_result=$(grep '^/proc/boot/test_endpoint: ' "$out/qnx-itest.log")
note "QEMU integration: $qemu_result"
note "$endpoint_result"
note 'result=PASS'
