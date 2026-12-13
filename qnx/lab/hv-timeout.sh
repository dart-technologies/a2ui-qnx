set -x
pipe_check=$(echo pipe-ready)
test "$pipe_check" = pipe-ready && sleep 0 && printf '' || { echo HV_END:1; exit 1; }
HV_CHECK=documented-timeout-probe
. /proc/boot/hv-setup.sh
pidin -p "$daemon" threads
sh -x /proc/boot/qnx_timeout_recovery.sh "$daemon" \
    on -u 4711:4711 -T a2ui_guest_t /proc/boot/a2ui-drive
rc=$?
echo "documented_timeout_probe_exit=$rc"
pidin -p "$daemon" threads
echo HV_END:$rc
