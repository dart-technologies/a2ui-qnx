#!/usr/bin/env bash
set -u
logs=$(realpath ../hv-logs/hardening-559c820)
for mode in "$@"; do
    (
        set -ex
        source /root/qnx800/qnxsdp-env.sh
        git rev-parse HEAD
        bash hv-verify.sh "$mode"
    ) > "$logs/$mode.log" 2>&1
    rc=$?
    printf '\nExit status: %s\n' "$rc" >> "$logs/$mode.log"
    printf '%s exit=%s\n' "$mode" "$rc"
done
