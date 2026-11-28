// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "uds_server.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <thread>
#include <vector>

#include "fd_stream.h"
#include "framing.h"
#include "transaction_server.h"

namespace a2ui {
namespace ports {

static_assert(kFrameCapBytes == kMaxRequestBytes, "frame cap must match the drive cap");

namespace {

constexpr int kIdleTimeoutMs = 10000;

void serveConnection(int conn, EndpointContext ctx, AuditSink audit) {
    FdStream stream(conn, kIdleTimeoutMs);
    for (;;) {
        char prefix[4];
        if (!stream.readFully(prefix, sizeof(prefix))) {
            break;  // EOF, timeout, or error: peer is done.
        }
        uint32_t len = decodeLength(prefix);
        if (len > kMaxRequestBytes) {
            std::string reply = requestTooLargeError();
            std::string frame;
            encodeFrame(reply, frame);  // error shape always fits
            stream.writeAll(frame);
            break;  // fail-closed: no resync on a hostile length
        }
        std::string request(len, '\0');
        if (len > 0 && !stream.readFully(request.data(), len)) {
            break;  // truncated body
        }
        std::string reply = driveTransaction(request, ctx);
        if (reply.size() > kMaxReplyBytes) {
            reply = replyTooLargeError();
        }
        if (audit) {
            audit(request, reply);  // what was sent, channel-seam style
        }
        std::string frame;
        if (!encodeFrame(reply, frame) || !stream.writeAll(frame)) {
            break;
        }
    }
    close(conn);
}

}  // namespace

int runUdsServer(const EndpointContext& ctx, const std::string& socketPath, AuditSink audit) {
    if (socketPath.size() + 1 > sizeof(sockaddr_un::sun_path)) {
        fprintf(stderr, "a2uid: socket path too long: %s\n", socketPath.c_str());
        return 1;
    }
    int listenFd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listenFd < 0) {
        perror("a2uid: socket");
        return 1;
    }
    unlink(socketPath.c_str());  // stale socket from an unclean stop
    sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, socketPath.c_str(), socketPath.size() + 1);
    if (bind(listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        perror("a2uid: bind");
        close(listenFd);
        return 1;
    }
    // chmod (not fchmod): macOS rejects fchmod on socket fds, Linux allows
    // it — the path form works on both.
    if (chmod(socketPath.c_str(), 0600) != 0) {
        perror("a2uid: chmod(socket)");
        close(listenFd);
        return 1;
    }
    if (listen(listenFd, 16) != 0) {
        perror("a2uid: listen");
        close(listenFd);
        return 1;
    }
    printf("a2uid: UDS drive seam at %s\n", socketPath.c_str());
    fflush(stdout);
    for (;;) {
        int conn = accept(listenFd, nullptr, nullptr);
        if (conn < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("a2uid: accept");
            close(listenFd);
            return 1;
        }
        std::thread(serveConnection, conn, ctx, audit).detach();
    }
    return 0;
}

}  // namespace ports
}  // namespace a2ui
