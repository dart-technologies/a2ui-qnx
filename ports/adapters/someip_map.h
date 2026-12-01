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
#include <map>
#include <mutex>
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
    int bits = 0;  // 0 = no bit test (threshold-only rule)
    bool hasThreshold = false;
    int thresholdOffset = 0;
    int thresholdWidth = 1;
    int thresholdGe = 0;
    int set = 0x1ff;
    int clear = 0;
};

// Parses rules JSON. False on any shape error (missing or unknown keys,
// non-integers, id parts outside 0..65535, byte outside 0..63, bits
// outside 1..255, malformed threshold, neither test present, set/clear
// outside 0..511, display outside [A-Za-z0-9_-] or longer than 64 chars).
// A rule may carry {"threshold": {"offset", "width" 1|2, "ge"}} instead of
// (or with) a bit test: big-endian u8/u16 at offset tested >= ge, ANDed
// with the bit test when both are present.
bool parseSomeipRules(const std::string& text, std::vector<SomeipRule>& rules);

// Evaluates one event payload. True + display/mask when a rule matches;
// the mask ORs every matching rule for the first matching display.
bool evalSomeipEvent(const std::vector<SomeipRule>& rules, uint16_t service, uint16_t instance,
                     uint16_t event, const uint8_t* data, int len, std::string& display,
                     int& mask);

// Per-display posting state for someip_bridge: epoch + last committed mask.
// Pure logic (no sockets, no vsomeip, internally locked): host-testable.
// The epoch defeats delivered-after-disconnected: a service going down bumps
// the epoch and forgets the mask, so an in-flight event or refresh tick from
// before the outage can neither post nor resurrect the reading. Displays
// come from the bridge's rule table, so entries stay bounded by rule count.
class DisplayPostState {
  public:
    struct Claim {
        uint64_t epoch = 0;
        bool changed = false;  // mask differs from the last committed one
        bool known = false;    // a mask was ever committed for this display
    };
    struct Snapshot {
        std::string display;
        int mask = 0;
        uint64_t epoch = 0;
    };

    // Claim the right to post (display, mask): captures the current epoch
    // and whether the mask changed. Never blocks.
    Claim claim(const std::string& display, int mask);
    // Current epoch, for the re-check under the bridge's post mutex.
    uint64_t epoch(const std::string& display) const;
    // Commit after a successful post; ignored when the epoch moved.
    void commit(const std::string& display, uint64_t epoch, int mask);
    // Service down: bump the epoch, forget the mask.
    void markDown(const std::string& display);
    // Refresh snapshot: one entry per display with a committed mask.
    std::vector<Snapshot> snapshot() const;

  private:
    struct Entry {
        uint64_t epoch = 0;
        bool known = false;
        int mask = 0;
    };
    mutable std::mutex mutex_;
    std::map<std::string, Entry> entries_;
};

}  // namespace ports
}  // namespace a2ui
