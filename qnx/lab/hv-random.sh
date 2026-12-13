start_pci() {
    slogger2
    export PCI_HW_MODULE=/lib/dll/pci/pci_hw-Intel_x86.so.3.1
    export PCI_SERVER_BUSCFG_MODULE=/lib/dll/pci/pci_server-buscfg-generic.so.3.0
    pci-server
}

start_random() {
    on -T hv_random_t /proc/boot/random -m 0444 -l devr-virtio.so:delay=1
    waitfor /dev/random 7 || { slog2info; return 1; }
    pidin -p random -f a_n
    pidin -p random channels
    slog2info
}
