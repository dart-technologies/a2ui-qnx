set -x
HV_CHECK=resource-matrix
. /proc/boot/hv-setup.sh
bench=/proc/boot/hv-bounds
sample() {
    echo "sample=$1"
    pidin -p "$daemon" mem
    pidin -p "$daemon" channels
    pidin -p "$daemon" times
}
sample idle
guest 4711 "$bench" uid small || fail
producer "$bench" signal '{"display":"driver","mask":0,"source":"delivered"}' || fail
guest 4711 "$bench" state fresh || fail
for phase in small capped; do
    pids=""
    for uid in 4720 4721 4722 4723 4724 4725 4726; do
        guest "$uid" "$bench" hold "$phase" &
        pids="$pids $!"
    done
    for uid in 4720 4721 4722 4723 4724 4725 4726; do
        waitfor "/tmp/$phase-ready-$uid" 20 || fail
    done
    guest 4730 "$bench" traffic channel &
    channel=$!
    guest 4731 "$bench" traffic resmgr &
    device=$!
    producer "$bench" traffic signal &
    signal=$!
    sample "$phase-28-held-under-traffic"
    wait "$channel" && wait "$device" && wait "$signal" || fail
    guest 4727 "$bench" hold "$phase" &
    pids="$pids $!"
    waitfor "/tmp/$phase-ready-4727" 20 || fail
    guest 4728 "$bench" overflow "$phase" &
    overflow=$!
    waitfor "/tmp/$phase-refused" 10 || fail
    "$bench" mark "/tmp/$phase-check" || fail
    waitfor "/tmp/$phase-checked" 10 || fail
    sample "$phase-32-held"
    "$bench" mark "/tmp/$phase-close" || fail
    wait "$overflow" || fail
    "$bench" mark "/tmp/$phase-end" || fail
    for process in $pids; do
        wait "$process" || fail
    done
    sample "$phase-recovered"
done
producer "$bench" signal '{"display":"driver","mask":0,"source":"delivered"}' || fail
guest 4711 "$bench" oversize large || fail
producer "$bench" signal '{"display":"driver","mask":0,"source":"disconnected"}' || fail
guest 4711 "$bench" state failclosed || fail
producer "$bench" signal '{"display":"driver","mask":0,"source":"delivered","maxStalenessMs":500}' || fail
guest 4711 "$bench" state fresh || fail
"$bench" delay 700 || fail
guest 4711 "$bench" state failclosed || fail
guest 4711 "$bench" restart before || fail
kill "$daemon" || fail
wait "$daemon"
test ! -e /dev/a2ui && test ! -e /dev/a2ui_signals && test ! -e /dev/name/local/a2ui || fail
launch
guest 4711 "$bench" restart after || fail
guest 4711 "$bench" state failclosed || fail
echo HV_END:0
