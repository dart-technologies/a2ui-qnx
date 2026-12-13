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
#ifdef A2UI_SECPOL
#include "request_permission.h"
#endif

namespace a2ui_qnx {

#ifdef A2UI_SECPOL
namespace {
RequestPermission proposalPermission;
}  // namespace
#endif

int attachChannel() {
#ifdef A2UI_SECPOL
    if (!proposalPermission.load("propose")) {
        fprintf(stderr, "a2uid: missing secpol proposal permission\n");
        return -1;
    }
#endif
    name_attach_t* attach = name_attach(nullptr, kChannelName, 0);
    if (attach == nullptr) {
        fprintf(stderr, "a2uid: name_attach(%s) failed: %s\n", kChannelName, strerror(errno));
        return -1;
    }
    return attach->chid;
}

int runChannelServer(int chid, const a2ui::EndpointContext& ctx, VerdictLog* log) {
    printf("a2uid: channel '%s' open (chid %d)\n", kChannelName, chid);
    fflush(stdout);

    std::vector<char> receive(a2ui::kMaxRequestBytes);
    for (;;) {
        _msg_info info;
        int rcvid = MsgReceive(chid, receive.data(), receive.size(), &info);
        if (rcvid == -1) {
            fprintf(stderr, "a2uid: MsgReceive failed: %s\n", strerror(errno));
            continue;
        }
        if (rcvid == 0) {
            // Pulse (e.g. name_attach internal): nothing to reply to.
            continue;
        }
#ifdef A2UI_SECPOL
        if (!proposalPermission.allows(info)) {
            MsgError(rcvid, EPERM);
            continue;
        }
#endif
        std::string reply;
        // info.srcmsglen is the sender's full length; info.msglen is what
        // landed in our buffer (capped at receive.size()). Reject on either
        // exceeding the cap, so a truncated oversize request can never parse
        // as a shorter valid one. (A negative field would wrap huge and also
        // reject — the safe direction.)
        const bool oversize = static_cast<std::size_t>(info.srcmsglen) > receive.size() ||
                              static_cast<std::size_t>(info.msglen) > receive.size();
        std::string request;
        if (oversize) {
            reply = a2ui::requestTooLargeError();
        } else {
            request.assign(receive.data(), static_cast<std::size_t>(info.msglen));
            reply = a2ui::driveTransaction(request, ctx);
        }
        // >= : the reply goes out with a trailing NUL, so size+1 must fit the
        // client's 256 KiB buffer; == without the fix overflows by one.
        if (reply.size() >= a2ui::kMaxReplyBytes) {
            reply = a2ui::replyTooLargeError();
        }
        if (log != nullptr) {
            log->append(request, reply);
        }
        // NUL-terminated: MsgSend returns the status, not a byte count, so
        // the client finds the end via the terminator.
        MsgReply(rcvid, EOK, reply.c_str(), reply.size() + 1);
    }
    return 0;
}

}  // namespace a2ui_qnx
