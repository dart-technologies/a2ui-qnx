#!/bin/sh
# Run inside an isolated QNX guest against the already-started daemon PID.
set -eu
case ${1:-} in
    ''|0*|1|*[!0-9]*) echo "usage: sh $0 DAEMON_PID [LAUNCHER ...] A2UI_DRIVE" >&2; exit 2 ;;
esac
pid=$1
shift
[ "$#" -gt 0 ] || exit 2

stopped() {
    snapshot=$(pidin -p "$pid" -F '%a %f') || return 1
    printf '%s\n' "$snapshot" | (
        while read -r row flags; do
            [ "$row" = "$pid" ] || continue
            # pidin %f prints hexadecimal process flags; _NTO_PF_STOPPED is 0x80.
            hex=${flags#0x}
            case $hex in ''|*[!0-9a-fA-F]*) exit 1 ;; esac
            [ "$((0x$hex & 0x80))" -ne 0 ]
            exit $?
        done
        exit 1
    )
}

probe() {
    limit=$1
    shift
    # The optional launcher must exec so $! is the actual client PID.
    "$@" &
    client=$!
    (
        sleep "$limit"
        kill -KILL "$client" 2>/dev/null || :
    ) &
    watchdog=$!
    result=0
    wait "$client" 2>/dev/null || result=$?
    kill "$watchdog" 2>/dev/null || :
    wait "$watchdog" 2>/dev/null || :
    client=
    watchdog=
}

cleanup() {
    if [ -n "${watchdog:-}" ]; then
        kill "$watchdog" 2>/dev/null || :
    fi
    if [ -n "${client:-}" ]; then
        kill -KILL "$client" 2>/dev/null || :
    fi
    if [ "${paused:-0}" = 1 ]; then
        kill -CONT "$pid" 2>/dev/null || :
    fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

for route in channel /dev/a2ui; do
    probe 2 "$@" --invoke purchase --via "$route" --ipc-timeout-ms 1000
    [ "$result" -eq 0 ] || exit 1
done
paused=1
kill -STOP "$pid"
tries=0
until stopped; do
    tries=$((tries + 1))
    if [ "$tries" -eq 3 ]; then
        echo "could not verify daemon stopped (pid $pid)" >&2
        exit 1
    fi
    sleep 1
done
for route in channel /dev/a2ui; do
    probe 1 "$@" --invoke purchase --via "$route" --ipc-timeout-ms 200
    if [ "$result" -eq 3 ]; then
        echo "$route: native ETIMEDOUT while stopped"
    elif [ "$result" -gt 128 ] &&
         [ "$(kill -l "$result" 2>/dev/null)" = KILL ]; then
        echo "$route: wall watchdog killed blocked client (not ETIMEDOUT)"
    else
        echo "$route: expected deadline while stopped, got exit $result" >&2
        exit 1
    fi
done
kill -CONT "$pid"
paused=0
for route in channel /dev/a2ui; do
    probe 2 "$@" --invoke purchase --via "$route" --ipc-timeout-ms 1000
    [ "$result" -eq 0 ] || exit 1
    echo "$route: recovered on first request after resume"
done
