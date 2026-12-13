set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
secpol -Q
if start_random; then
    echo "Unexpected readiness without a Virtio RNG device"
    fail
fi
test ! -e /dev/random || fail
audit=/tmp/verdict.jsonl
on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened --verdict-log "$audit"
rc=$?
echo "withheld_entropy_daemon_exit=$rc"
test "$rc" = 1 && test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals &&
    test ! -e /dev/name/local/a2ui && test ! -e "$audit" || fail
echo "withheld_entropy_left_no_endpoints_or_audit"
echo HV_END:0
