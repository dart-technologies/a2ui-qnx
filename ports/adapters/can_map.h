// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Pure CAN-to-signal mapping for the SocketCAN bring-up adapter. Programs
// replace this rule table with their DBC-derived mapping; the shape stays:
// a CAN frame either resolves to a registry update or it does not.
//
// Rules JSON: {"rules": [{"display": "driver", "id": 416, "byte": 1,
// "bits": 4, "set": 511, "clear": 0}, ...]} — when frame id matches and
// (data[byte] & bits) != 0, the display's mask becomes `set`, else `clear`.
// First matching rule wins; no match (or byte past the frame) posts nothing.
// Source is always delivered: a live bus frame IS a delivered reading.
#include <cstdint>
#include <string>
#include <vector>

namespace a2ui {
namespace ports {

struct CanRule {
    std::string display;
    uint32_t id = 0;
    int byte = 0;
    int bits = 0;
    int set = 0x1ff;
    int clear = 0;
};

// Parses rules JSON. False on any shape error (missing keys, non-integers,
// byte outside 0..7, bits outside 1..255, negative masks, display outside
// [A-Za-z0-9_-] — displays render into JSON, so the charset is closed).
// Frame ids compare raw 32-bit: extended frames carry CAN_EFF_FLAG in the
// id, so EFF rules must include the flag bit.
bool parseCanRules(const std::string& text, std::vector<CanRule>& rules);

// Evaluates one frame. True + display/mask when a rule matches.
bool evalCanFrame(const std::vector<CanRule>& rules, uint32_t id, const uint8_t* data,
                  int len, std::string& display, int& mask);

}  // namespace ports
}  // namespace a2ui
