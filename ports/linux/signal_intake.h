// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Linux/AGL trusted signal intake: Unix-domain DATAGRAM socket. Each datagram
// is one complete update (same JSON shape as /dev/a2ui_signals, same parser,
// same 4 KiB cap); the sender gets a one-line ack ("ok\n" or
// "error: <reason>\n"). Datagrams preserve message boundaries the way resmgr
// writes do — no framing, no accumulation, no partial reads. Socket file is
// 0600: only the daemon's user (i.e. the safety-domain vehicle stack) may
// post. Guests never get this path.
#include <future>
#include <string>

#include "endpoint.h"

namespace a2ui {
namespace ports {

// Serves state updates and trusted voice transactions. Signals readiness through ready
// (false = bind failed, so callers fail fast instead of running half-dead);
// never blocks on it. Returns only on fatal error.
int runSignalIntake(EndpointContext ctx, const std::string& socketPath,
                    std::promise<bool> ready = std::promise<bool>());

// Handles one datagram and returns its acknowledgment or voice verdict.
std::string handleSignalDatagram(const EndpointContext& ctx, const std::string& text);

}  // namespace ports
}  // namespace a2ui
