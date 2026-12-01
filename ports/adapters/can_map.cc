// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "can_map.h"

#include <algorithm>

#include "bounded_json.h"

namespace a2ui {
namespace ports {
namespace {
bool parseCanRulesInner(const std::string& text, std::vector<CanRule>& rules);

bool noUnknownKeys(const Json& entry) {
    for (auto it = entry.begin(); it != entry.end(); ++it) {
        const std::string& key = it.key();
        if (key != "display" && key != "id" && key != "extended" && key != "byte" &&
            key != "bits" && key != "set" && key != "clear") {
            return false;
        }
    }
    return true;
}
}  // namespace

bool parseCanRules(const std::string& text, std::vector<CanRule>& rules) {
    // try/catch-all: is_number_integer does not bound the int range, so a
    // hostile 9999999999999 would otherwise throw out_of_range instead of
    // rejecting. Any failure rejects.
    try {
        return parseCanRulesInner(text, rules);
    } catch (const std::exception&) {
        return false;
    }
}

namespace {
bool parseCanRulesInner(const std::string& text, std::vector<CanRule>& rules) {
    Json wire;
    wire = BoundedJsonParser::parse(text);
    if (!wire.is_object() || !wire.contains("rules") || !wire["rules"].is_array()) {
        return false;
    }
    std::vector<CanRule> parsed;
    for (const Json& entry : wire["rules"]) {
        if (!entry.is_object() || !noUnknownKeys(entry) || !entry.contains("display") ||
            !entry["display"].is_string() || !entry.contains("id") ||
            !entry["id"].is_number_integer() || !entry.contains("byte") ||
            !entry["byte"].is_number_integer() || !entry.contains("bits") ||
            !entry["bits"].is_number_integer() || !entry.contains("set") ||
            !entry["set"].is_number_integer() || !entry.contains("clear") ||
            !entry["clear"].is_number_integer()) {
            return false;
        }
        CanRule rule;
        rule.display = entry["display"].get<std::string>();
        if (rule.display.empty() || rule.display.size() > 64) {
            return false;
        }
        for (char c : rule.display) {
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-';
            if (!ok) {
                return false;
            }
        }
        int64_t id = entry["id"].get<int64_t>();
        int64_t byte = entry["byte"].get<int64_t>();
        int64_t bits = entry["bits"].get<int64_t>();
        int64_t set = entry["set"].get<int64_t>();
        int64_t clear = entry["clear"].get<int64_t>();
        bool extended = false;
        if (entry.contains("extended")) {
            if (!entry["extended"].is_boolean()) {
                return false;
            }
            extended = entry["extended"].get<bool>();
        }
        // int64 first: get<int>() silently truncates out-of-range values, so
        // range-check before narrowing (a hostile 2^32+1 would forge 1).
        // Ids are 29-bit CAN: the EFF flag rides the extended bool because
        // raw flag ids cannot pass the bounded parser's int32 range.
        constexpr int64_t kCanEffFlag = 0x80000000LL;
        constexpr int64_t kMaxCanId = 0x1fffffffLL;
        // set/clear cap at 0x1ff: the resolve path masks to 9 bits, so
        // larger values would silently lose bits at enforce time.
        if (id < 0 || id > kMaxCanId || byte < 0 || byte > 7 || bits < 1 || bits > 255 ||
            set < 0 || set > 511 || clear < 0 || clear > 511) {
            return false;
        }
        rule.id = static_cast<uint32_t>(id) | (extended ? static_cast<uint32_t>(kCanEffFlag) : 0u);
        rule.byte = static_cast<int>(byte);
        rule.bits = static_cast<int>(bits);
        rule.set = static_cast<int>(set);
        rule.clear = static_cast<int>(clear);
        parsed.push_back(rule);
    }
    rules = parsed;
    return true;
}

}  // namespace

std::vector<std::pair<uint32_t, uint32_t>> canFilterSpecs(
    const std::vector<CanRule>& rules) {
    std::vector<std::pair<uint32_t, uint32_t>> specs;
    for (const CanRule& rule : rules) {
        uint32_t mask = (rule.id & kCanEffFlag) != 0 ? (kCanEffFlag | kCanEffMask)
                                                     : kCanSffMask;
        std::pair<uint32_t, uint32_t> spec{rule.id, mask};
        if (std::find(specs.begin(), specs.end(), spec) == specs.end()) {
            specs.push_back(spec);
        }
    }
    return specs;
}

bool evalCanFrame(const std::vector<CanRule>& rules, uint32_t id, const uint8_t* data,
                  int len, std::string& display, int& mask) {
    if (data == nullptr || len < 0) {
        return false;
    }
    for (const CanRule& rule : rules) {
        if (rule.id != id || rule.byte >= len) {
            continue;
        }
        display = rule.display;
        mask = (data[rule.byte] & rule.bits) != 0 ? rule.set : rule.clear;
        return true;
    }
    return false;
}

}  // namespace ports
}  // namespace a2ui
