set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
umask 077
audit=/tmp/verdict.jsonl
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
start_random || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/hv-matrix deny-read /dev/random || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened --verdict-log "$audit"
rc=$?
echo "unreadable_entropy_exit=$rc"
test "$rc" = 1 || fail
test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui && test ! -e "$audit" || fail
echo HV_END:0
