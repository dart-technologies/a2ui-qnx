#!/bin/bash
set -eo pipefail
set -x
mode=$1
fragment=docs/hardening/a2uid.secpol
lab=hv-lab.secpol
guest=hv-negative.sh
policy=( "$fragment" "$lab" )
rng=( -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 )
case "$mode" in
    matrix|audit|lifecycle|race-allow|resource|resource-cap|resource-supported|timeout|jitter|principal|actions)
        guest=hv-$mode.sh
        if [[ $mode == race-allow ]]; then guest=hv-race.sh; fi
        ;;
    no-policy|unloaded)
        guest=hv-no-policy.sh
        if [[ $mode == no-policy ]]; then policy=(); fi
        ;;
    no-mount)
        sed '/^mount_point /d' "$fragment" > hv-no-mount.secpol
        policy=( hv-no-mount.secpol "$lab" )
        ;;
    no-permission)
        sed '/:a2ui_ipc propose;/d; s/{ propose signal }/{ signal }/' "$fragment" > hv-no-permission.secpol
        policy=( hv-no-permission.secpol "$lab" )
        ;;
    unreadable)
        guest=hv-unreadable.sh
        sed '/^allow a2ui_init_t hv_random_ch_t:channel connect;$/d' "$lab" > hv-unreadable.secpol
        policy=( "$fragment" hv-unreadable.secpol )
        ;;
    withheld)
        guest=hv-withheld.sh
        rng=()
        ;;
    entropy-fault)
        guest=hv-entropy-fault.sh
        ;;
    restricted-fragment)
        guest=hv-restricted.sh
        policy=( "$fragment" )
        ;;
    policy-merged|policy-fragment)
        guest=hv-policy.sh
        if [[ $mode == policy-fragment ]]; then policy=( "$fragment" ); fi
        ;;
    race-deny)
        guest=hv-race.sh
        sed '/settypeid:a2ui_run_t/d' "$fragment" > hv-race-deny.secpol
        policy=( hv-race-deny.secpol "$lab" )
        ;;
    race-locked)
        guest=hv-race.sh
        sed -e '/^    unlock$/d' -e 's/^    -public_channel$/    public_channel/' "$fragment" > hv-race-locked.secpol
        policy=( hv-race-locked.secpol "$lab" )
        ;;
    *) exit 2 ;;
esac
sed "s,=./hv-case.sh,=./$guest," hv.bld > "hv-$mode.bld"
if (( ${#policy[@]} )); then
    secpolcompile -o "hv-$mode.bin" "${policy[@]}"
    sha256sum "hv-$mode.bin"
    printf 'secpol.bin=./hv-%s.bin\n' "$mode" >> "hv-$mode.bld"
fi
if [[ $mode == race-* ]]; then
    printf '%s\n' 'hv-delayed=./hv-delayed' >> "hv-$mode.bld"
    sha256sum hv-delayed
    if [[ $mode != race-allow ]]; then
        printf '%s\n' 'hv-expect-drop-failure=./hv-race.sh' >> "hv-$mode.bld"
    fi
fi
if [[ $mode == entropy-fault ]]; then
    printf '%s\n' 'hv-entropy-fault=./hv-entropy-fault' >> "hv-$mode.bld"
    sha256sum hv-entropy-fault
fi
case "$mode" in
    resource|resource-cap)
        printf '%s\n' 'hv-setup.sh=./hv-setup.sh' 'hv-bounds=./hv-bounds' >> "hv-$mode.bld"
        ;;
    resource-supported)
        printf '%s\n' 'hv-setup.sh=./hv-setup.sh' 'hv-bounds=./hv-bounds' \
            'hv-resource.sh=./hv-resource.sh' >> "hv-$mode.bld"
        ;;
    timeout)
        printf '%s\n' 'hv-setup.sh=./hv-setup.sh' 'libfsnotify.so.1' 'toybox' 'libz.so.2' \
            'qnx_timeout_recovery.sh=docs/hardening/evidence/qnx_timeout_recovery.sh' \
            '[type=link] /proc/boot/sleep=/proc/boot/toybox' \
            '[type=link] /proc/boot/printf=/proc/boot/toybox' >> "hv-$mode.bld"
        ;;
    jitter)
        printf '%s\n' 'hv-setup.sh=./hv-setup.sh' 'jitter_probe=qnx/jitter_probe' >> "hv-$mode.bld"
        ;;
    principal)
        printf '%s\n' 'hv-setup.sh=./hv-setup.sh' 'hv-principal=./hv-principal' >> "hv-$mode.bld"
        ;;
    actions)
        printf '%s\n' 'hv-setup.sh=./hv-setup.sh' 'hv-actions=./hv-actions' >> "hv-$mode.bld"
        ;;
esac
mkifs -v "hv-$mode.bld" "hv-$mode.ifs"
sha256sum "hv-$mode.ifs" qnx/a2uid-hardened
if [[ $mode == principal ]]; then
    python3 -u hv-principal.py "hv-$mode.ifs" "${rng[@]}"
elif [[ $mode == lifecycle ]]; then
    logs=../hv-logs/hardening-559c820
    for boot in 1 2; do
        python3 hv-qemu.py "hv-$mode.ifs" "${rng[@]}" | tee "$logs/boot$boot.serial"
    done
    python3 -c 'import re,sys; pairs=[re.search(r"boot_token_id=(\S+) boot_token_tag=(\S+)",open(f).read()).groups() for f in sys.argv[1:]]; assert pairs[0][0] == pairs[1][0] and pairs[0][1] != pairs[1][1]; print("Same token ID, different tag across boots")' "$logs"/boot{1,2}.serial
else
    python3 hv-qemu.py "hv-$mode.ifs" "${rng[@]}"
fi
