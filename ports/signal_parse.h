// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Portable signal-update parser, shared by every signal intake (QNX resmgr
// /dev/a2ui_signals, Linux UDS datagram). One update is one JSON object:
//   {"display": "driver", "mask": 511, "source": "delivered",
//    "maxString": 0, "maxItems": 0, "maxDepth": 0, "maxStalenessMs": 0}
// display/mask/source are required; source is delivered|disconnected|demo
// (never never-delivered: that state is the absence of a reading, and the
// Demo source only resolves behind EndpointContext::allowDemoSignals).
// Budgets and staleness default to 0 (uncapped / never expires); negative
// masks and negative staleness reject. Pure function: no time, no IO, so
// backends share intake semantics byte-for-byte by construction.
#include <cstdint>
#include <string>

#include "json.h"
#include "signal_registry.h"

namespace a2ui {

// Parses one update object into registry arguments. staleNs is
// maxStalenessMs converted to nanoseconds. Returns false on any shape
// error, leaving all outputs untouched.
bool parseSignalUpdate(const Json& wire, std::string& display, int& mask,
                       RestrictionsSource& source, int& maxString, int& maxItems, int& maxDepth,
                       int64_t& staleNs);

}  // namespace a2ui
