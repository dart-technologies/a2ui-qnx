// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "channel_server.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

#include <string>
#include <vector>

#include "endpoint.h"

namespace a2ui_qnx {

int runChannelServer() {
    name_attach_t* attach = name_attach(nullptr, kChannelName, 0);
    if (attach == nullptr) {
        fprintf(stderr, "a2uid: name_attach(%s) failed: %s\n", kChannelName, strerror(errno));
        return 1;
    }
    printf("a2uid: channel '%s' open (chid %d)\n", kChannelName, attach->chid);
    fflush(stdout);

    std::vector<char> receive(kMaxRequestBytes);
    for (;;) {
        _msg_info info;
        int rcvid = MsgReceive(attach->chid, receive.data(), receive.size(), &info);
        if (rcvid == -1) {
            fprintf(stderr, "a2uid: MsgReceive failed: %s\n", strerror(errno));
            continue;
        }
        if (rcvid == 0) {
            // Pulse (e.g. name_attach internal): nothing to reply to.
            continue;
        }
        std::string reply;
        // info.msglen is the sender's full length; refuse only what did not
        // fit (== fits exactly).
        if (static_cast<std::size_t>(info.msglen) > receive.size()) {
            reply = "{\"error\":{\"category\":\"malformed\",\"message\":\"request exceeds 64KiB\"}}\n";
        } else {
            reply = a2ui::driveTransaction(std::string(receive.data(), info.msglen));
        }
        if (reply.size() > kMaxReplyBytes) {
            reply = "{\"error\":{\"category\":\"integrity\",\"message\":\"reply exceeds 256KiB\"}}\n";
        }
        // NUL-terminated: MsgSend returns the status, not a byte count, so
        // the client finds the end via the terminator.
        MsgReply(rcvid, EOK, reply.c_str(), reply.size() + 1);
    }
    return 0;
}

}  // namespace a2ui_qnx
