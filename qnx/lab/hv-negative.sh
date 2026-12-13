set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
pidin info
umask 077
audit=/tmp/verdict.jsonl
: > "$audit" || fail
chown 4710:4710 "$audit" || fail
chmod 0600 "$audit" || fail
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
secpol -Q
start_random || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened --verdict-log "$audit"
rc=$?
echo "negative_startup_exit=$rc"
test "$rc" = 1 || fail
test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui || fail
/proc/boot/hv-matrix lines "$audit" 0 || fail
echo HV_END:0
