// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "uds_server.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <system_error>
#include <thread>

#include "serve_transaction.h"

namespace a2ui {
namespace ports {

int runUdsServer(const EndpointContext& ctx, const std::string& socketPath, AuditSink audit,
                 std::promise<bool> ready, ConnectionLimits limits, UdsAccess access) {
    auto setReady = [&ready](bool ok) {
        try {
            ready.set_value(ok);
        } catch (const std::future_error&) {  // NOLINT: double-set is benign
        }
    };
    if (socketPath.size() + 1 > sizeof(sockaddr_un::sun_path)) {
        fprintf(stderr, "a2uid: socket path too long: %s\n", socketPath.c_str());
        setReady(false);
        return 1;
    }
    int listenFd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listenFd < 0) {
        perror("a2uid: socket");
        setReady(false);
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
        setReady(false);
        return 1;
    }
    // chmod (not fchmod): macOS rejects fchmod on socket fds, Linux allows
    // it — the path form works on both.
    if ((access.guestGroup &&
         chown(socketPath.c_str(), static_cast<uid_t>(-1), *access.guestGroup) != 0) ||
        chmod(socketPath.c_str(), access.guestGroup ? 0660 : 0600) != 0) {
        perror("a2uid: chmod(socket)");
        close(listenFd);
        setReady(false);
        return 1;
    }
    if (listen(listenFd, 16) != 0) {
        perror("a2uid: listen");
        close(listenFd);
        setReady(false);
        return 1;
    }
    printf("a2uid: UDS drive seam at %s\n", socketPath.c_str());
    fflush(stdout);
    if (!access.guestGroup) {
        installShutdownHandler(socketPath);
    }
    setReady(true);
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
        Peer peer = kUnclassifiedPeer;
#if defined(__linux__)
        struct ucred credentials{};
        socklen_t length = sizeof(credentials);
        if (getsockopt(conn, SOL_SOCKET, SO_PEERCRED, &credentials, &length) != 0 ||
            length != sizeof(credentials) || credentials.pid <= 0 ||
            (access.priority && credentials.uid != geteuid())) {
            close(conn);
            continue;
        }
        peer = access.priority ? kPriorityPeer : static_cast<Peer>(credentials.uid);
#endif
        if (!tryAcquireConnection(peer, limits)) {
            close(conn);  // saturated: refuse, don't spawn
            continue;
        }
        try {
            std::thread(serveFramedConnection, conn, ctx, audit, peer,
                        limits.frameTimeoutMs).detach();
        } catch (const std::system_error&) {
            // Thread exhaustion must refuse one connection, not leak a slot
            // and an FD permanently.
            releaseConnection(peer);
            close(conn);
        }
    }
    return 0;
}

}  // namespace ports
}  // namespace a2ui
