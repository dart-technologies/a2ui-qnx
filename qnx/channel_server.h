// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Native synchronous IPC seam: name_attach + MsgReceive/MsgReply around the
// portable endpoint. Clients send one request-JSON message (see endpoint.h)
// and get one reply-JSON message back. Pulses are ignored. Oversize messages
// are refused, never truncated.

#include <string>

namespace a2ui_qnx {

constexpr const char* kChannelName = "a2ui";
constexpr std::size_t kMaxRequestBytes = 64 * 1024;
constexpr std::size_t kMaxReplyBytes = 256 * 1024;

// Runs the channel server loop. Returns only on fatal error.
int runChannelServer();

}  // namespace a2ui_qnx
