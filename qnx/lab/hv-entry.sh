set -x
fixture_fail() { echo HV_END:1; exit 1; }
pipe || fixture_fail
devf-ram -s0,4m,,,64k || fixture_fail
waitfor /dev/fs0p0 5 || fixture_fail
flashctl -p /dev/fs0p0 -e -f -n /tmp -m || fixture_fail
chmod 1777 /tmp || fixture_fail
. /proc/boot/hv-case.sh
