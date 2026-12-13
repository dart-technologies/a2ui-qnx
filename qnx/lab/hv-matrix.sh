set -x
fail() { echo HV_END:1; exit 1; }
. /proc/boot/hv-random.sh
. /proc/boot/hv-public-baseline.sh
pidin info
umask 077
echo "foreign fixture" > /tmp/foreign-fixture || fail
: > /tmp/verdict.jsonl || fail
chown 4710:4710 /tmp/verdict.jsonl || fail
chmod 0600 /tmp/verdict.jsonl || fail
audit=/tmp/verdict.jsonl
private=/tmp/hv-audit
if /proc/boot/hv-matrix private-dir "$private"; then
    audit="$private/verdict.jsonl"
    : > "$audit" || fail
    chown 4710:4710 "$audit" "$private" || fail
fi
start_pci || fail
secpolpush /proc/boot/secpol.bin || fail
secpol -Q
secpol -f ability -a public_channel -t a2ui_run_t
secpol -t a2ui_run_t -f default
secpol -t a2ui_run_t -f capability
secpolmonitor -anprsu &
monitor=$!
start_random || fail
on -u 4710:4710 -T a2ui_init_t /proc/boot/a2uid-hardened --verdict-log "$audit" &
daemon=$!
waitfor /dev/a2ui_signals 5
echo "signal_path_wait_exit=$?"
pidin -p a2uid-hardened -f a_n
pidin -p a2uid-hardened channels
public_probes
result=$?
record() {
    label=$1
    expected=$2
    shift 2
    "$@"
    rc=$?
    echo "case=$label expected=$expected observed=$rc"
    test "$rc" = "$expected" || result=1
}
guest() { on -u 4711:4711 -T a2ui_guest_t "$@"; }
producer() { on -u 4712:4712 -T a2ui_signal_t "$@"; }
bench=/proc/boot/hv-matrix
drive=/proc/boot/a2ui-drive
record foreign_control 0 "$bench" foreign
record reserved_attach 0 on -u 4710:4710 -T a2ui_run_t "$bench" restricted-attach
record privileged_priority 0 on -u 4710:4710 -T a2ui_run_t "$bench" restricted-priority
if ! kill -0 "$daemon" 2>/dev/null; then
    wait "$daemon"
    echo "daemon_startup_exit=$?"
    test ! -e /dev/name/local/a2ui && test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals &&
        echo "no_stale_endpoints"
    record parked_channel 0 guest "$drive" --scenario nyc_qnx_concierge
    record parked_resmgr 0 guest "$drive" --scenario nyc_qnx_concierge --via /dev/a2ui
    record pre_dispatch_audit_count 0 "$bench" lines "$audit" 0
    fail
fi
record guest_metadata 0 guest "$bench" metadata /dev/a2ui 4711
record signal_metadata 0 producer "$bench" metadata /dev/a2ui_signals 4712
record guest_metadata_mutation 0 guest "$bench" mutate /dev/a2ui
record signal_metadata_mutation 0 producer "$bench" mutate /dev/a2ui_signals
record guest_no_audit 0 guest "$bench" deny "$audit"
record producer_no_audit 0 producer "$bench" deny "$audit"
if test "$audit" != /tmp/verdict.jsonl; then
    record guest_no_audit_dir 0 guest "$bench" deny-read "$private"
    record producer_no_audit_dir 0 producer "$bench" deny-read "$private"
fi
record signal_first 0 producer "$drive" --signal --display driver --mask 0 --source delivered
record guest_no_signal 0 guest "$bench" deny /dev/a2ui_signals
record guest_signal_write 1 guest "$drive" --signal --display driver --mask 1ff --source delivered
record guest_signal_on_channel 0 guest "$bench" signal-on-proposal channel
record guest_signal_on_device 0 guest "$bench" signal-on-proposal device
record producer_no_device 0 producer "$bench" deny /dev/a2ui
record producer_no_channel 0 producer "$bench" deny-channel
record unrelated_no_device 0 on -u 4711:4711 -T hv_unrelated_t "$bench" deny /dev/a2ui
record unrelated_no_channel 0 on -u 4711:4711 -T hv_unrelated_t "$bench" deny-channel
record parked_channel 0 guest "$drive" --scenario nyc_qnx_concierge
record parked_resmgr 0 guest "$drive" --scenario nyc_qnx_concierge --via /dev/a2ui
record parked_admit_channel 0 guest "$bench" admit channel 0
record parked_admit_resmgr 0 guest "$bench" admit device 0
record signal_driving 0 producer "$drive" --signal --display driver --mask 1ff --source delivered
record driving_channel 0 guest "$drive" --scenario nyc_qnx_concierge
record driving_resmgr 0 guest "$drive" --scenario nyc_qnx_concierge --via /dev/a2ui
record driving_admit_channel 0 guest "$bench" admit channel 511
record driving_admit_resmgr 0 guest "$bench" admit device 511
record signal_disconnected 0 producer "$drive" --signal --display driver --mask 0 --source disconnected
record disconnected_admit_channel 0 guest "$bench" admit channel 511 false
record disconnected_admit_resmgr 0 guest "$bench" admit device 511 false
record short_lived_signal 0 producer "$bench" short-lived-signal
record fresh_admit_channel 0 guest "$bench" admit channel 0 true
record fresh_admit_resmgr 0 guest "$bench" admit device 0 true
record wait_for_stale 0 "$bench" delay 4
record stale_admit_channel 0 guest "$bench" admit channel 511 false
record stale_admit_resmgr 0 guest "$bench" admit device 511 false
record wait_for_audit 0 "$bench" delay 1
record audit_count 0 "$bench" lines "$audit" 26
kill "$monitor"
echo HV_END:$result
