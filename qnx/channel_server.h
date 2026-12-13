// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Native synchronous IPC seam: name_attach + MsgReceive/MsgReply around the
// portable endpoint. Clients send one request-JSON message (see endpoint.h)
// and get one reply-JSON message back. Pulses are ignored. Oversize messages
// are refused, never truncated.

#include <string>

#include "endpoint.h"
#include "transaction_server.h"
#include "verdict_log.h"

namespace a2ui_qnx {

constexpr const char* kChannelName = "a2ui";
// Limits and error shapes live in ports/transaction_server.h, shared by every
// backend. kMaxRequestBytes/kMaxReplyBytes resolve as a2ui:: constants.

int attachChannel();

// Runs the channel server loop, resolving vehicle state per ctx.
// Appends one audit line per transaction when log is non-null.
// Returns only on fatal error.
int runChannelServer(int chid, const a2ui::EndpointContext& ctx, VerdictLog* log);

}  // namespace a2ui_qnx
