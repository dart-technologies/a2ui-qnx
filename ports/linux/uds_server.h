// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Linux/AGL backend for the drive contract: Unix-domain stream socket,
// length-prefixed frames (ports/framing.h), one EndpointContext shared by
// all connections. Each connection serves sequential transactions until the
// peer closes or idles out; connections run on detached threads (the daemon
// is verdict-bound, not connection-bound: a stuck peer can only stall its
// own thread). Oversize lengths get the shared error shape and the
// connection closes — fail-closed, no resync guessing. The socket file is
// created 0600, or 0660 for an explicitly configured guest group. Byte-identical
// verdicts to the QNX seams by construction (same driveTransaction()).
#include <future>
#include <optional>
#include <sys/types.h>

#include "endpoint.h"
#include "serve_transaction.h"

namespace a2ui {
namespace ports {

struct UdsAccess {
    std::optional<gid_t> guestGroup;
    bool priority = false;
};

// Serves forever. Signals readiness through ready (false = bind failed, so
// callers fail fast instead of running half-dead); never blocks on it.
// Returns only on fatal error.
int runUdsServer(const EndpointContext& ctx, const std::string& socketPath, AuditSink audit = {},
                 std::promise<bool> ready = std::promise<bool>(), ConnectionLimits limits = {},
                 UdsAccess access = {});

}  // namespace ports
}  // namespace a2ui
