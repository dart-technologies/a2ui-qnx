set -x
fixture_fail() { echo "W1_SETUP_EXIT:1"; exit 1; }
pipe || fixture_fail
devf-ram -s0,4m,,,64k || fixture_fail
waitfor /dev/fs0p0 5 || fixture_fail
flashctl -p /dev/fs0p0 -e -f -n /tmp -m || fixture_fail
chmod 1777 /tmp || fixture_fail
HV_CHECK=w1-native
. /proc/boot/hv-setup.sh

rc=0
run() {
    "$@"
    status=$?
    echo "boot check exit=$status: $*"
    test "$status" -eq 0 || rc=1
}
run producer /proc/boot/hv-actions signal
run guest 4711 /proc/boot/hv-actions channel
run guest 4711 /proc/boot/hv-actions resmgr
run guest 4710 /proc/boot/fault_probe
for suite in test_action_class test_action_policy test_component_type test_handoff \
    test_message_processor test_pruner test_restriction_policy test_runtime_key \
    test_value_limits test_visible_tree; do
    run "/proc/boot/$suite"
done
run /proc/boot/test_conformance_vectors /proc/boot/conformance.json
run /proc/boot/test_corpus_vectors /proc/boot/use-case-corpus.json
echo "W1_BOOT_EXIT:$rc"
