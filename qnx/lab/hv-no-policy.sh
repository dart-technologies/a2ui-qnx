set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
pidin info
start_pci || fail
random -m 0444 -l devr-virtio.so:delay=1
waitfor /dev/random 7 || { slog2info; fail; }
if test -e /proc/boot/secpol.bin; then
    echo "policy_file_present_but_not_pushed"
else
    echo "policy_file_absent"
fi
secpol -Q
on -u 4710:4710 /proc/boot/a2uid-hardened --verdict-log /tmp/nopolicy.jsonl
rc=$?
echo "no_policy_exit=$rc"
test "$rc" = 1 && test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui || fail
echo HV_END:0
