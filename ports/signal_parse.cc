// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_parse.h"

namespace a2ui {

// Hoisted verbatim from the QNX resmgr intake: same checks, same order, same
// defaults. Any behavior change here must land with the shared unit tests in
// tests/test_signal_parse.cc updated to match.
//
// try/catch-all: is_number_integer does not bound the int range, so a hostile
// 9999999999999 would otherwise throw out_of_range past the resmgr/intake
// callers and kill the daemon. Any failure rejects.
bool parseSignalUpdate(const Json& wire, std::string& display, int& mask,
                       RestrictionsSource& source, int& maxString, int& maxItems, int& maxDepth,
                       int64_t& staleNs) {
    try {
        if (!wire.is_object() || !wire.contains("display") || !wire["display"].is_string() ||
            !wire.contains("mask") || !wire["mask"].is_number_integer() ||
            !wire.contains("source") || !wire["source"].is_string()) {
            return false;
        }
        // Closed shape: a typo'd key (maxitems) must fail loudly, not parse
        // as "uncapped". Same key set the bridges emit.
        for (auto it = wire.begin(); it != wire.end(); ++it) {
            const std::string& key = it.key();
            if (key != "display" && key != "mask" && key != "source" &&
                key != "maxString" && key != "maxItems" && key != "maxDepth" &&
                key != "maxStalenessMs") {
                return false;
            }
        }
        // int64 first: get<int>() silently truncates out-of-range values
        // (no throw), so a hostile 2^32+511 would forge mask 511.
        int64_t wideMask = wire["mask"].get<int64_t>();
        if (wideMask < 0 || wideMask > 2147483647LL) {
            return false;
        }
        int rawMask = static_cast<int>(wideMask);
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
            // Only the unrepresentable rejects; in-range negatives pass
            // through to the downstream sanitize, as before.
            int64_t wide = wire[key].get<int64_t>();
            if (wide < -2147483648LL || wide > 2147483647LL) {
                return false;
            }
            out = static_cast<int>(wide);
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
    } catch (const std::exception&) {
        return false;
    }
}

}  // namespace a2ui
