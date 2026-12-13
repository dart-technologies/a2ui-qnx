set -x
HV_CHECK=jitter
. /proc/boot/hv-setup.sh
/proc/boot/jitter_probe
rc=$?
echo "jitter_probe_exit=$rc"
echo HV_END:$rc
