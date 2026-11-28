// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Linux/AGL backend for the drive contract: Unix-domain stream socket,
// length-prefixed frames (ports/framing.h), one EndpointContext shared by
// all connections. Each connection serves sequential transactions until the
// peer closes or idles out; connections run on detached threads (the daemon
// is verdict-bound, not connection-bound: a stuck peer can only stall its
// own thread). Oversize lengths get the shared error shape and the
// connection closes — fail-closed, no resync guessing. The socket file is
// created 0600: only the daemon's user may drive it. Byte-identical
// verdicts to the QNX seams by construction (same driveTransaction()).
#include <functional>
#include <string>

#include "endpoint.h"

namespace a2ui {
namespace ports {

// Appends one audit line per transaction; bound to VerdictLog::append by the
// daemon, to a vector by tests. Keeps ports/ free of the verdict_log type.
using AuditSink = std::function<void(const std::string& request, const std::string& reply)>;

// Serves forever. Returns only on fatal error (bind/listen/accept failure).
int runUdsServer(const EndpointContext& ctx, const std::string& socketPath, AuditSink audit = {});

}  // namespace ports
}  // namespace a2ui
