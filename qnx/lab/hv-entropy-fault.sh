set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
start_random || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/test_runtime_key || fail
audit=/tmp/verdict.jsonl
for HV_ENTROPY_FAULT in non-character short-eof io-error; do
    export HV_ENTROPY_FAULT
    on -u 4710:4710 -T a2ui_init_t /proc/boot/hv-entropy-fault --verdict-log "$audit"
    rc=$?
    echo "entropy_fixture=$HV_ENTROPY_FAULT daemon_exit=$rc"
    test "$rc" = 1 && test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals &&
        test ! -e /dev/name/local/a2ui && test ! -e "$audit" || fail
done
echo HV_END:0
