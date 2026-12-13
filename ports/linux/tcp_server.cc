// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "tcp_server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <system_error>
#include <thread>

namespace a2ui {
namespace ports {

int runTcpServer(const EndpointContext& ctx, int port, AuditSink audit,
                 std::promise<bool> ready, ConnectionLimits limits) {
    auto setReady = [&ready](bool ok) {
        try {
            ready.set_value(ok);
        } catch (const std::future_error&) {  // NOLINT: double-set is benign
        }
    };
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "a2uid: bad demo TCP port %d\n", port);
        setReady(false);
        return 1;
    }
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd < 0) {
        perror("a2uid: tcp socket");
        setReady(false);
        return 1;
    }
    int reuse = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<uint16_t>(port));
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);  // never 0.0.0.0
    if (bind(listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        perror("a2uid: tcp bind");
        close(listenFd);
        setReady(false);
        return 1;
    }
    if (listen(listenFd, 16) != 0) {
        perror("a2uid: tcp listen");
        close(listenFd);
        setReady(false);
        return 1;
    }
    printf("a2uid: DEMO TCP drive seam on 127.0.0.1:%d (no auth: dev only)\n", port);
    fflush(stdout);
    setReady(true);
    for (;;) {
        int conn = accept(listenFd, nullptr, nullptr);
        if (conn < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("a2uid: tcp accept");
            close(listenFd);
            return 1;
        }
        const Peer peer = kDemoTcpPeer;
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
