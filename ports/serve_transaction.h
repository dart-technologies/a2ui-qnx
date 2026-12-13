// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// One framed-transaction loop shared by every stream seam (UDS drive
// server, TCP demo seam, future virtio/vsock backends): length-prefixed
// frames in, driveTransaction out, audit what was sent. Owns nothing;
// closes the fd when the peer is done.
#include <functional>
#include <string>

#include "endpoint.h"

namespace a2ui {
namespace ports {

using AuditSink = std::function<void(const std::string& request, const std::string& reply)>;

struct ConnectionLimits {
    int total = 32;
    int perProcess = 4;
    int frameTimeoutMs = 2000;
};

constexpr int kDemoTcpPeer = -1;

void serveFramedConnection(int conn, const EndpointContext& ctx, AuditSink audit,
                           int peer = 0, int timeoutMs = ConnectionLimits{}.frameTimeoutMs);

// Accept-loop guards, shared by the UDS and TCP drive servers:
//  - installShutdownHandler arms SIGINT/SIGTERM to unlink socketPath and
//    re-raise (default disposition) so stale sockets never survive.
//  - tryAcquireConnection caps live connections (fail-closed past 32);
//    releaseConnection returns the slot. A guest fork-bombing connects
//    gets refusals, not thread/FD exhaustion.
void installShutdownHandler(const std::string& socketPathToUnlink);
bool tryAcquireConnection(int peer = 0, ConnectionLimits limits = {});
void releaseConnection(int peer = 0);

}  // namespace ports
}  // namespace a2ui
