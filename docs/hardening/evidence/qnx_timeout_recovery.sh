#!/bin/sh
# Run in an isolated QNX guest; the disposable daemon may be killed on failure.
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

start_client() {
    # The optional launcher must exec so $! is the actual client PID.
    "$@" &
    client=$!
}

await_client() {
    remaining=$1
    while kill -0 "$client" 2>/dev/null; do
        [ "$remaining" -gt 0 ] || return 1
        sleep 1
        remaining=$((remaining - 1))
    done
    result=0
    wait "$client" 2>/dev/null || result=$?
    client=
}

resume_daemon() {
    kill -CONT "$pid" || return 1
    paused=0
}

cleanup() {
    if [ -n "${client:-}" ]; then
        kill -KILL "$client" 2>/dev/null || :
    fi
    if [ "${paused:-0}" = 1 ]; then
        resume_daemon 2>/dev/null || :
    fi
    if [ -n "${client:-}" ] && ! await_client 1; then
        echo "client still blocked; terminating disposable daemon" >&2
        kill -KILL "$pid" 2>/dev/null || :
        if ! await_client 2; then
            echo "client did not release after daemon termination; check the guest supervisor" >&2
        fi
    fi
}

healthy() {
    start_client "$@" --invoke purchase --via "$route" --ipc-timeout-ms 1000
    if ! await_client 2 || [ "$result" -ne 0 ]; then
        echo "$route: healthy request failed or exceeded wall deadline" >&2
        return 1
    fi
}

stop_daemon() {
    paused=1
    kill -STOP "$pid"
    tries=0
    until stopped; do
        tries=$((tries + 1))
        if [ "$tries" -eq 3 ]; then
            echo "could not verify daemon stopped (pid $pid)" >&2
            return 1
        fi
        sleep 1
    done
}

reply_blocked() {
    threads=$(pidin -p "$client" -F '%a %b %J %B') || return 1
    printf '%s\n' "$threads" | (
        while read -r process thread state dependency; do
            [ "$process" = "$client" ] && [ "$state" = REPLY ] || continue
            case $dependency in "$pid"|"$pid "*) exit 0 ;; esac
        done
        exit 1
    )
}

trap cleanup EXIT
trap 'exit 1' HUP INT TERM

for route in channel /dev/a2ui; do
    healthy "$@"
    stop_daemon
    start_client "$@" --invoke purchase --via "$route" --ipc-timeout-ms 200
    if await_client 1; then
        if [ "$result" -ne 3 ]; then
            echo "$route: unexpected exit $result while daemon stopped" >&2
            exit 1
        fi
        echo "$route: native ETIMEDOUT while stopped"
        resume_daemon
    else
        if ! reply_blocked; then
            echo "$route: no native deadline and client not observed in REPLY on daemon" >&2
            exit 1
        fi
        resume_daemon
        if ! await_client 2; then
            echo "$route: REPLY-blocked client did not release on resume" >&2
            exit 1
        fi
        case $result in
            0|3) echo "$route: REPLY held past deadline; released after resume (exit $result)" ;;
            *) echo "$route: unexpected client exit $result after resume" >&2; exit 1 ;;
        esac
    fi
    healthy "$@"
    echo "$route: first fresh request succeeded after resume"
done
