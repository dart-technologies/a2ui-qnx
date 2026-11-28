// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_parse.h"

namespace a2ui {

// Hoisted verbatim from the QNX resmgr intake: same checks, same order, same
// defaults. Any behavior change here must land with the shared unit tests in
// tests/test_signal_parse.cc updated to match.
bool parseSignalUpdate(const Json& wire, std::string& display, int& mask,
                       RestrictionsSource& source, int& maxString, int& maxItems, int& maxDepth,
                       int64_t& staleNs) {
    if (!wire.is_object() || !wire.contains("display") || !wire["display"].is_string() ||
        !wire.contains("mask") || !wire["mask"].is_number_integer() ||
        !wire.contains("source") || !wire["source"].is_string()) {
        return false;
    }
    int rawMask = wire["mask"].get<int>();
    if (rawMask < 0) {
        return false;
    }
    const std::string& name = wire["source"].get<std::string>();
    if (name == "delivered") {
        source = RestrictionsSource::Delivered;
    } else if (name == "disconnected") {
        source = RestrictionsSource::Disconnected;
    } else if (name == "demo") {
        source = RestrictionsSource::Demo;
    } else {
        return false;
    }
    auto optInt = [&](const char* key, int& out) {
        if (!wire.contains(key)) {
            out = 0;
            return true;
        }
        if (!wire[key].is_number_integer()) {
            return false;
        }
        out = wire[key].get<int>();
        return true;
    };
    int staleMs = 0;
    if (!optInt("maxString", maxString) || !optInt("maxItems", maxItems) ||
        !optInt("maxDepth", maxDepth) || !optInt("maxStalenessMs", staleMs) || staleMs < 0) {
        return false;
    }
    display = wire["display"].get<std::string>();
    mask = rawMask;
    staleNs = static_cast<int64_t>(staleMs) * 1000000;
    return true;
}

}  // namespace a2ui
