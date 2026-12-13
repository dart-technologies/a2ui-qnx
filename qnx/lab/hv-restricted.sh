set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-public-baseline.sh
umask 077
echo "foreign fixture" > /tmp/foreign-fixture || fail
secpolmonitor -anpru -f secpol_probe -f hv-matrix &
monitor=$!
/proc/boot/hv-matrix delay 1 || fail
secpolpush /proc/boot/secpol.bin || fail
secpol -Q
secpol -f capability -t a2ui_run_t
public_probes
probe=$?
on -u 4710:4710 -T a2ui_run_t /proc/boot/hv-matrix restricted-priority
priority=$?
echo "privileged_priority_exit=$priority"
kill "$monitor"
test "$probe" = 0 && test "$priority" = 0 || fail
echo HV_END:0
