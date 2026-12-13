set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
umask 077
bench=/proc/boot/hv-matrix
start_pci || fail
private=/tmp/hv-audit
"$bench" private-dir "$private" || fail
audit="$private/verdict.jsonl"
"$bench" seed-audit "$audit" || fail
chown 4710:4710 "$audit" "$private" || fail
secpolpush /proc/boot/secpol.bin || fail
start_random || fail
guest() { on -u 4711:4711 -T a2ui_guest_t "$@"; }
producer() { on -u 4712:4712 -T a2ui_signal_t "$@"; }
guest "$bench" deny-read "$private" || fail
producer "$bench" deny-read "$private" || fail
guest "$bench" deny "$audit" || fail
producer "$bench" deny "$audit" || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened --verdict-log "$audit" --verdict-log-max-mb 1 --verdict-log-keep 2 &
waitfor /dev/a2ui 7 || fail
guest /proc/boot/a2ui-drive --scenario nyc_qnx_concierge || fail
"$bench" delay 1 || fail
"$bench" lines "$audit" 1 || fail
"$bench" lines "$audit.1" 1 || fail
echo HV_END:0
