// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// TCP demo seam: the same framed transactions as the UDS drive server, on
// 127.0.0.1 ONLY, behind --demo-tcp. Exists so off-device harnesses (the
// emulator via adb reverse, remote loop tests) can drive a dev daemon; it
// is NOT a production seam (no auth, no TLS, loopback-bound by design).
// Production guest transports are virtio/vsock (see VIRTIO-DESIGN.md).
#include <future>
#include <string>

#include "endpoint.h"
#include "serve_transaction.h"

namespace a2ui {
namespace ports {

// Serves forever on 127.0.0.1:port. Signals readiness through ready (false =
// bind failed, so callers fail fast instead of running half-dead); never
// blocks on it. Returns only on fatal error.
int runTcpServer(const EndpointContext& ctx, int port, AuditSink audit = {},
                 std::promise<bool> ready = std::promise<bool>(), ConnectionLimits limits = {});

}  // namespace ports
}  // namespace a2ui
