set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
umask 077
audit=/tmp/verdict.jsonl
: > "$audit" || fail
chown 4710:4710 "$audit" || fail
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
secpol -Q
secpol -f ability -a public_channel -t a2ui_run_t
secpol -f ability -a public_channel -t a2ui_init_t
start_random || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/hv-delayed --verdict-log "$audit" &
daemon=$!
waitfor /tmp/hv-paused 5 || fail
drive=/proc/boot/a2ui-drive
guest() { on -u 4711:4711 -T a2ui_guest_t "$drive" "$@"; }
producer() { on -u 4712:4712 -T a2ui_signal_t "$drive" "$@"; }
(guest --scenario nyc_qnx_concierge; echo "$?" > /tmp/channel.rc) &
c=$!
(guest --scenario nyc_qnx_concierge --via /dev/a2ui; echo "$?" > /tmp/device.rc) &
d=$!
(producer --signal --display driver --mask 0 --source delivered; echo "$?" > /tmp/signal.rc) &
s=$!
/proc/boot/hv-matrix delay 1 || fail
pidin -p hv-delayed -f a_n
pidin -p hv-delayed channels
test ! -s "$audit" && test ! -e /tmp/channel.rc && test ! -e /tmp/device.rc && test ! -e /tmp/signal.rc || fail
echo "pre_drop_completed_requests=0 pre_drop_audit_bytes=0"
wait "$c"
wait "$d"
wait "$s"
read channel < /tmp/channel.rc
read device < /tmp/device.rc
read signal < /tmp/signal.rc
echo "after_drop_client_exit: channel=$channel device=$device signal=$signal"
if test -e /proc/boot/hv-expect-drop-failure; then
    wait "$daemon"
    rc=$?
    test "$rc" = 1 && test "$channel" != 0 && test "$device" != 0 && test "$signal" != 0 || fail
    test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui || fail
    /proc/boot/hv-matrix lines "$audit" 0 || fail
else
    test "$channel" = 0 && test "$device" = 0 && test "$signal" = 0 || fail
    /proc/boot/hv-matrix delay 1 || fail
    /proc/boot/hv-matrix lines "$audit" 2 || fail
fi
echo HV_END:0
