// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Pure SOME/IP-event-to-signal mapping for the vsomeip bring-up adapter.
// Same rule-table idea as the CAN bridge: programs replace the table with
// their service catalog; the shape stays.
//
// Rules JSON: {"rules": [{"display": "driver", "service": 4660,
// "instance": 22136, "eventgroup": 1, "event": 32769, "byte": 0, "bits": 1,
// "set": 511, "clear": 0}, ...]} — when an event arrives for
// service/instance/event and (payload[byte] & bits) != 0, the display's
// mask becomes `set`, else `clear`. First matching rule wins.
#include <cstdint>
#include <string>
#include <vector>

namespace a2ui {
namespace ports {

struct SomeipRule {
    std::string display;
    uint16_t service = 0;
    uint16_t instance = 0;
    uint16_t eventgroup = 0;
    uint16_t event = 0;
    int byte = 0;
    int bits = 0;
    int set = 0x1ff;
    int clear = 0;
};

// Parses rules JSON. False on any shape error (missing or unknown keys,
// non-integers, id parts outside 0..65535, byte outside 0..7, bits outside
// 1..255, set/clear outside 0..511, display outside [A-Za-z0-9_-] or longer
// than 64 chars).
bool parseSomeipRules(const std::string& text, std::vector<SomeipRule>& rules);

// Evaluates one event payload. True + display/mask when a rule matches.
bool evalSomeipEvent(const std::vector<SomeipRule>& rules, uint16_t service, uint16_t instance,
                     uint16_t event, const uint8_t* data, int len, std::string& display,
                     int& mask);

}  // namespace ports
}  // namespace a2ui
