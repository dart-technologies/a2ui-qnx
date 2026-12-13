set -x
fail() { echo HV_END:1; exit 1; }
secpolpush /proc/boot/secpol.bin || fail
secpol -Q || fail
for type in a2ui_init_t a2ui_run_t; do
    secpol -f ability -a public_channel -t "$type" || fail
done
echo HV_END:0
