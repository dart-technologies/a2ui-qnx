set -x
HV_CHECK=parked-actions
. /proc/boot/hv-setup.sh
producer /proc/boot/hv-actions signal || fail
guest 4711 /proc/boot/hv-actions channel || fail
guest 4711 /proc/boot/hv-actions resmgr || fail
echo HV_END:0
