// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "someip_map.h"

#include "bounded_json.h"

namespace a2ui {
namespace ports {

namespace {

bool validDisplay(const std::string& display) {
    if (display.empty() || display.size() > 64) {
        return false;
    }
    for (char c : display) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

bool noUnknownKeys(const Json& entry) {
    for (auto it = entry.begin(); it != entry.end(); ++it) {
        const std::string& key = it.key();
        if (key != "display" && key != "service" && key != "instance" &&
            key != "eventgroup" && key != "event" && key != "byte" && key != "bits" &&
            key != "set" && key != "clear" && key != "threshold") {
            return false;
        }
    }
    return true;
}

bool noUnknownThresholdKeys(const Json& threshold) {
    for (auto it = threshold.begin(); it != threshold.end(); ++it) {
        const std::string& key = it.key();
        if (key != "offset" && key != "width" && key != "ge") {
            return false;
        }
    }
    return true;
}

bool u16(const Json& entry, const char* key, uint16_t& out) {
    if (!entry.contains(key) || !entry[key].is_number_integer()) {
        return false;
    }
    // int64 first: get<int>() silently truncates out-of-range values.
    int64_t value = entry[key].get<int64_t>();
    if (value < 0 || value > 65535) {
        return false;
    }
    out = static_cast<uint16_t>(value);
    return true;
}

bool parseSomeipRulesInner(const std::string& text, std::vector<SomeipRule>& rules);

}  // namespace

bool parseSomeipRules(const std::string& text, std::vector<SomeipRule>& rules) {
    // try/catch-all: is_number_integer does not bound the int range, so a
    // hostile 9999999999999 would otherwise throw out_of_range instead of
    // rejecting. Any failure rejects.
    try {
        return parseSomeipRulesInner(text, rules);
    } catch (const std::exception&) {
        return false;
    }
}

namespace {
bool parseSomeipRulesInner(const std::string& text, std::vector<SomeipRule>& rules) {
    Json wire;
    wire = BoundedJsonParser::parse(text);
    if (!wire.is_object() || !wire.contains("rules") || !wire["rules"].is_array()) {
        return false;
    }
    std::vector<SomeipRule> parsed;
    for (const Json& entry : wire["rules"]) {
        if (!entry.is_object() || !noUnknownKeys(entry) || !entry.contains("display") ||
            !entry["display"].is_string() || !entry.contains("set") ||
            !entry["set"].is_number_integer() || !entry.contains("clear") ||
            !entry["clear"].is_number_integer()) {
            return false;
        }
        // Bits and threshold are each optional, but at least one test must
        // be present; byte rides with bits (validated when present).
        bool hasBits = entry.contains("bits");
        bool hasThreshold = entry.contains("threshold");
        bool hasByte = entry.contains("byte");
        if ((!hasBits && !hasThreshold) || (hasBits && !hasByte) ||
            (hasByte && !entry["byte"].is_number_integer()) ||
            (hasBits && !entry["bits"].is_number_integer())) {
            return false;
        }
        SomeipRule rule;
        rule.display = entry["display"].get<std::string>();
        int64_t byte = hasByte ? entry["byte"].get<int64_t>() : 0;
        int64_t bits = hasBits ? entry["bits"].get<int64_t>() : 0;
        int64_t set = entry["set"].get<int64_t>();
        int64_t clear = entry["clear"].get<int64_t>();
        if (!validDisplay(rule.display) || !u16(entry, "service", rule.service) ||
            !u16(entry, "instance", rule.instance) || !u16(entry, "eventgroup", rule.eventgroup) ||
            !u16(entry, "event", rule.event)) {
            return false;
        }
        if (hasThreshold) {
            const Json& threshold = entry["threshold"];
            if (!threshold.is_object() || !noUnknownThresholdKeys(threshold) ||
                !threshold.contains("offset") || !threshold["offset"].is_number_integer() ||
                !threshold.contains("width") || !threshold["width"].is_number_integer() ||
                !threshold.contains("ge") || !threshold["ge"].is_number_integer()) {
                return false;
            }
            int64_t offset = threshold["offset"].get<int64_t>();
            int64_t width = threshold["width"].get<int64_t>();
            int64_t ge = threshold["ge"].get<int64_t>();
            int64_t geMax = (width == 1) ? 255 : (width == 2 ? 65535 : -1);
            if (offset < 0 || offset > 63 || geMax < 0 || ge < 0 || ge > geMax) {
                return false;
            }
            rule.hasThreshold = true;
            rule.thresholdOffset = static_cast<int>(offset);
            rule.thresholdWidth = static_cast<int>(width);
            rule.thresholdGe = static_cast<int>(ge);
        }
        // set/clear cap at 0x1ff: the resolve path masks to 9 bits, so
        // larger values would silently lose bits at enforce time. An
        // explicit bits: 0 rejects (absence already means "no bit test").
        if (byte < 0 || byte > 63 || (hasBits && (bits < 1 || bits > 255)) || set < 0 ||
            set > 511 || clear < 0 || clear > 511) {
            return false;
        }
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

DisplayPostState::Claim DisplayPostState::claim(const std::string& display, int mask) {
    std::lock_guard<std::mutex> lock(mutex_);
    Entry& entry = entries_[display];
    Claim out;
    out.epoch = entry.epoch;
    out.known = entry.known;
    out.changed = !entry.known || entry.mask != mask;
    return out;
}

uint64_t DisplayPostState::epoch(const std::string& display) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(display);
    return it == entries_.end() ? 0 : it->second.epoch;
}

void DisplayPostState::commit(const std::string& display, uint64_t epoch, int mask) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(display);
    if (it == entries_.end() || it->second.epoch != epoch) {
        return;  // service went down mid-post: never resurrect the reading
    }
    it->second.known = true;
    it->second.mask = mask;
}

void DisplayPostState::markDown(const std::string& display) {
    std::lock_guard<std::mutex> lock(mutex_);
    Entry& entry = entries_[display];
    ++entry.epoch;
    entry.known = false;
}

std::vector<DisplayPostState::Snapshot> DisplayPostState::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Snapshot> out;
    for (const auto& [display, entry] : entries_) {
        if (entry.known) {
            out.push_back(Snapshot{display, entry.mask, entry.epoch});
        }
    }
    return out;
}

bool evalSomeipEvent(const std::vector<SomeipRule>& rules, uint16_t service, uint16_t instance,
                     uint16_t event, const uint8_t* data, int len, std::string& display,
                     int& mask) {
    if (data == nullptr || len < 0) {
        return false;
    }
    bool matched = false;
    int composed = 0;
    for (const SomeipRule& rule : rules) {
        if (rule.service != service || rule.instance != instance || rule.event != event ||
            rule.byte >= len) {
            continue;
        }
        if (rule.hasThreshold && rule.thresholdOffset + rule.thresholdWidth > len) {
            continue;  // cannot evaluate: not our signal (same as byte>=len)
        }
        bool hit = true;
        if (rule.bits != 0) {
            hit = (data[rule.byte] & rule.bits) != 0;
        }
        if (hit && rule.hasThreshold) {
            int value = data[rule.thresholdOffset];
            if (rule.thresholdWidth == 2) {
                value = (value << 8) | data[rule.thresholdOffset + 1];
            }
            hit = value >= rule.thresholdGe;
        }
        if (!matched) {
            display = rule.display;
            matched = true;
        } else if (rule.display != display) {
            continue;  // first display wins; OR composes within it
        }
        composed |= hit ? rule.set : rule.clear;
    }
    if (matched) {
        mask = composed;
    }
    return matched;
}

}  // namespace ports
}  // namespace a2ui
