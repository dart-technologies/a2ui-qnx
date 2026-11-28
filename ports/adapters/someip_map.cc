// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "someip_map.h"

#include "bounded_json.h"

namespace a2ui {
namespace ports {

namespace {

bool validDisplay(const std::string& display) {
    if (display.empty()) {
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

bool u16(const Json& entry, const char* key, uint16_t& out) {
    if (!entry.contains(key) || !entry[key].is_number_integer()) {
        return false;
    }
    int value = entry[key].get<int>();
    if (value < 0 || value > 65535) {
        return false;
    }
    out = static_cast<uint16_t>(value);
    return true;
}

}  // namespace

bool parseSomeipRules(const std::string& text, std::vector<SomeipRule>& rules) {
    Json wire;
    try {
        wire = BoundedJsonParser::parse(text);
    } catch (const std::exception&) {
        return false;
    }
    if (!wire.is_object() || !wire.contains("rules") || !wire["rules"].is_array()) {
        return false;
    }
    std::vector<SomeipRule> parsed;
    for (const Json& entry : wire["rules"]) {
        if (!entry.is_object() || !entry.contains("display") ||
            !entry["display"].is_string() || !entry.contains("byte") ||
            !entry["byte"].is_number_integer() || !entry.contains("bits") ||
            !entry["bits"].is_number_integer() || !entry.contains("set") ||
            !entry["set"].is_number_integer() || !entry.contains("clear") ||
            !entry["clear"].is_number_integer()) {
            return false;
        }
        SomeipRule rule;
        rule.display = entry["display"].get<std::string>();
        rule.byte = entry["byte"].get<int>();
        rule.bits = entry["bits"].get<int>();
        rule.set = entry["set"].get<int>();
        rule.clear = entry["clear"].get<int>();
        if (!validDisplay(rule.display) || !u16(entry, "service", rule.service) ||
            !u16(entry, "instance", rule.instance) || !u16(entry, "eventgroup", rule.eventgroup) ||
            !u16(entry, "event", rule.event)) {
            return false;
        }
        if (rule.byte < 0 || rule.byte > 7 || rule.bits < 1 || rule.bits > 255 ||
            rule.set < 0 || rule.clear < 0) {
            return false;
        }
        parsed.push_back(rule);
    }
    rules = parsed;
    return true;
}

bool evalSomeipEvent(const std::vector<SomeipRule>& rules, uint16_t service, uint16_t instance,
                     uint16_t event, const uint8_t* data, int len, std::string& display,
                     int& mask) {
    if (data == nullptr || len < 0) {
        return false;
    }
    for (const SomeipRule& rule : rules) {
        if (rule.service != service || rule.instance != instance || rule.event != event ||
            rule.byte >= len) {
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
