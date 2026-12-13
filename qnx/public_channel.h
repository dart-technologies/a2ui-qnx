// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>

namespace a2ui_qnx {

inline bool dropPublicChannel() {
    const int rc = procmgr_ability(
        0, PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK |
               PROCMGR_AID_PUBLIC_CHANNEL,
        PROCMGR_AID_EOL);
    if (rc != EOK) {
        fprintf(stderr, "a2uid: public_channel lockdown failed: %s\n", strerror(rc));
        return false;
    }

    const int chid = ChannelCreate(0);
    if (chid == -1) {
        const int err = errno;
        if (err == EPERM) {
            return true;
        }
        fprintf(stderr, "a2uid: public_channel denial check failed: %s\n", strerror(err));
        return false;
    }
    ChannelDestroy(chid);
    fputs("a2uid: public_channel denial not established\n", stderr);
    return false;
}

}  // namespace a2ui_qnx
