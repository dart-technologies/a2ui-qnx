#!/usr/bin/env bash
set -ex
source /root/qnx800/qnxsdp-env.sh
git rev-parse HEAD
for helper in hv-matrix hv-token hv-actions hv-bounds hv-principal; do
    qcc -Vgcc_ntox86_64 -O2 -Wall -Wextra -Werror -std=gnu++17 -Icore -Iports \
        -Ithird-party "$helper.cc" -o "$helper"
done
flags=(-Vgcc_ntox86_64 -O2 -Wall -Wextra -Werror -std=gnu++17
       -fstack-protector-strong -fPIE -Wformat=2 -Wformat-security -D_FORTIFY_SOURCE=2
       -pie -Wl,-z,relro,-z,now -Wl,-z,noexecstack -Icore -Iports -Iports/linux
       -Iports/adapters -Ithird-party -Ithird-party/monocypher -UA2UI_LEGACY_QNX_DEMO_SALT
       -DA2UI_SECPOL -DA2UI_HARDENED_PROFILE=1)
qcc "${flags[@]}" -Wl,--wrap=secpol_transition_type -o hv-delayed \
    qnx/a2uid.cc qnx/channel_server.cc qnx/resmgr_frontend.cc hv-race-wrap.cc qnx/libcore_qnx.a -lsecpol
qcc "${flags[@]}" -Wl,--wrap=open,--wrap=fstat,--wrap=read -o hv-entropy-fault \
    qnx/a2uid.cc qnx/channel_server.cc qnx/resmgr_frontend.cc hv-entropy-wrap.cc qnx/libcore_qnx.a -lsecpol
