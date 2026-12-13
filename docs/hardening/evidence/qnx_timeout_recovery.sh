#!/bin/sh
# Run inside an isolated QNX guest against the already-started daemon PID.
set -eu
case ${1:-} in
    ''|0*|1|*[!0-9]*) echo "usage: sh $0 DAEMON_PID [LAUNCHER ...] A2UI_DRIVE" >&2; exit 2 ;;
esac
pid=$1
shift
[ "$#" -gt 0 ] || exit 2

for route in channel /dev/a2ui; do
    "$@" --invoke purchase --via "$route" --ipc-timeout-ms 1000
done
trap 'kill -CONT "$pid" 2>/dev/null || :' EXIT
trap 'exit 1' HUP INT TERM
kill -STOP "$pid"
for route in channel /dev/a2ui; do
    result=0
    "$@" --invoke purchase --via "$route" --ipc-timeout-ms 200 || result=$?
    if [ "$result" -ne 3 ]; then
        echo "$route: expected native ETIMEDOUT, got exit $result" >&2
        exit 1
    fi
    echo "$route: ETIMEDOUT while stopped"
done
kill -CONT "$pid"
trap - EXIT HUP INT TERM
for route in channel /dev/a2ui; do
    "$@" --invoke purchase --via "$route" --ipc-timeout-ms 1000
    echo "$route: recovered on first request after resume"
done
