fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
umask 022
audit=/tmp/a2ui-verdicts.jsonl
: > "$audit" || fail
chown 4710:4710 "$audit" || fail
chmod 0600 "$audit" || fail
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
secpol -Q
secpol -f ability -a public_channel -t a2ui_run_t
start_random || fail
launch() {
    on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened --verdict-log "$audit" &
    daemon=$!
    if ! { waitfor /dev/a2ui 7 && waitfor /dev/a2ui_signals 7 && kill -0 "$daemon"; }; then
        if ! kill -0 "$daemon" 2>/dev/null; then
            wait "$daemon"
            echo "daemon_startup_exit=$?"
        fi
        if test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui; then
            echo "no_stale_endpoints"
        fi
        test -s "$audit" || echo "pre_dispatch_audit_empty"
        echo "BLOCKED: daemon unavailable before $HV_CHECK"
        fail
    fi
}
guest() {
    uid=$1
    shift
    on -u "$uid:4711" -T a2ui_guest_t "$@"
}
producer() { on -u 4712:4712 -T a2ui_signal_t "$@"; }
pidin info
launch
pidin -p "$daemon" -f a_n
pidin -p "$daemon" arguments
