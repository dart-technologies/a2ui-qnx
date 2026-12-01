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
//
// Extended frames: {"id": <29-bit id>, "extended": true} — the flag bit is
// a bool, not part of the id, because the bounded parser rejects integers
// outside int32 range (a raw 0x80000001 id could never parse).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace a2ui {
namespace ports {

// SocketCAN id layout, mirrored from <linux/can.h> (which this portable
// mapper cannot include). can_bridge.cc static_asserts the values.
inline constexpr uint32_t kCanEffFlag = 0x80000000u;
inline constexpr uint32_t kCanEffMask = 0x1fffffffu;
inline constexpr uint32_t kCanSffMask = 0x7ffu;

struct CanRule {
    std::string display;
    uint32_t id = 0;
    int byte = 0;
    int bits = 0;
    int set = 0x1ff;
    int clear = 0;
};

// Parses rules JSON. False on any shape error (missing or unknown keys,
// non-integers, id outside the 29-bit CAN range, byte outside 0..7, bits
// outside 1..255, set/clear outside 0..511, display outside [A-Za-z0-9_-]
// or longer than 64 chars — displays render into JSON, so the charset is
// closed). Frame ids compare raw 32-bit against
// id | (extended ? CAN_EFF_FLAG : 0).
bool parseCanRules(const std::string& text, std::vector<CanRule>& rules);

// Evaluates one frame. True + display/mask when a rule matches.
bool evalCanFrame(const std::vector<CanRule>& rules, uint32_t id, const uint8_t* data,
                  int len, std::string& display, int& mask);

// Kernel filter specs for one socket: (can_id, can_mask) pairs, one per
// distinct rule id (duplicates merge: the kernel ORs entries). Empty rules
// yield no specs: the bridge installs a zero-length CAN_RAW_FILTER, which
// drops every frame in kernel space instead of waking userland for frames
// eval would discard.
std::vector<std::pair<uint32_t, uint32_t>> canFilterSpecs(
    const std::vector<CanRule>& rules);

}  // namespace ports
}  // namespace a2ui
