// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// libFuzzer harness: the signal-update parser returns false on hostile
// input. The wire JSON parses first (nlohmann errors are expected); the
// parser itself must answer true/false, never throw.
#include <cstddef>
#include <cstdint>
#include <string>

#include "json.h"
#include "signal_parse.h"
#include "signal_registry.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string input(reinterpret_cast<const char*>(data), size);
    a2ui::Json wire;
    try {
        wire = a2ui::Json::parse(input);
    } catch (const nlohmann::detail::exception&) {
        return 0;
    }
    std::string display;
    int mask = 0, maxString = 0, maxItems = 0, maxDepth = 0;
    int64_t staleNs = 0;
    a2ui::RestrictionsSource source = a2ui::RestrictionsSource::NeverDelivered;
    (void)a2ui::parseSignalUpdate(wire, display, mask, source, maxString, maxItems, maxDepth,
                                  staleNs);
    return 0;
}
