set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
pidin info
umask 077
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
secpol -Q
init() { on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened "$@"; }
guest() { on -u 4711:4711 -T a2ui_guest_t "$@"; }
audit=/tmp/verdicts.jsonl
clean() {
    test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui && test ! -e "$audit"
}
init --salt 0000000000000001 --verdict-log "$audit"
rc=$?
echo "salt_rejected_exit=$rc"
test "$rc" = 2 && clean || fail
init --key dummy --verdict-log "$audit"
rc=$?
echo "key_rejected_exit=$rc"
test "$rc" = 2 && clean || fail
a2uid-hardened --verdict-log "$audit"
rc=$?
echo "root_rejected_exit=$rc"
test "$rc" = 1 && clean || fail
test ! -e /dev/random || fail
init --verdict-log "$audit"
rc=$?
echo "absent_entropy_exit=$rc"
test "$rc" = 1 && clean || fail
echo "absent_entropy_left_no_endpoints_or_audit"
start_random || fail
on -u 4710:4710 -T a2ui_run_t /proc/boot/hv-matrix deny-read /dev/random || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/test_runtime_key || fail
: > "$audit" || fail
chown 4710:4710 "$audit" || fail
chmod 0600 "$audit" || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened --verdict-log "$audit" &
launcher=$!
if ! waitfor /dev/a2ui 7; then
    wait "$launcher"
    echo "runtime_key_healthy_daemon_startup_exit=$?"
    fail
fi
pidin -p a2uid-hardened arguments
pidin -p a2uid-hardened -f a_n
guest /proc/boot/hv-token issue || fail
kill "$launcher" || fail
wait "$launcher"
test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui || fail
init --verdict-log "$audit" &
waitfor /dev/a2ui 7 || fail
guest /proc/boot/hv-token restart || fail
/proc/boot/hv-matrix delay 1 || fail
/proc/boot/hv-matrix lines "$audit" 6 || fail
echo HV_END:0
