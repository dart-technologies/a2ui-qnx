set -x
HV_CHECK=oversized-projection-refusal
. /proc/boot/hv-setup.sh
producer /proc/boot/hv-bounds signal '{"display":"driver","mask":0,"source":"delivered"}' || fail
guest 4711 /proc/boot/hv-bounds oversize large || fail
echo HV_END:0
