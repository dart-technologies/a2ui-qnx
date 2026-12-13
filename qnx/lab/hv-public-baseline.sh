public_probes() {
    grant_result=0
    echo "active PUBLIC_CHANNEL before direct probe (UID/GID 4710:4710, a2ui_run_t)"
    secpol -f ability -a public_channel -t a2ui_run_t || grant_result=1
    on -u 4710:4710 -T a2ui_run_t /proc/boot/secpol_probe /tmp/foreign-fixture
    direct=$?
    echo "direct_probe_exit=$direct (expected baseline: 1)"
    echo "active PUBLIC_CHANNEL before from-init probe (UID/GID 4710:4710, a2ui_init_t)"
    secpol -f ability -a public_channel -t a2ui_run_t || grant_result=1
    secpol -f ability -a public_channel -t a2ui_init_t || grant_result=1
    on -u 4710:4710 -T a2ui_init_t /proc/boot/secpol_probe --from-init /tmp/foreign-fixture
    from_init=$?
    echo "from_init_probe_exit=$from_init"
    test "$grant_result" = 0 && test "$direct" = 1 && test "$from_init" = 0
}
