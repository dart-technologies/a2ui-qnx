// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "can_map.h"

#include "bounded_json.h"

namespace a2ui {
namespace ports {

bool parseCanRules(const std::string& text, std::vector<CanRule>& rules) {
    Json wire;
    try {
        wire = BoundedJsonParser::parse(text);
    } catch (const std::exception&) {
        return false;
    }
    if (!wire.is_object() || !wire.contains("rules") || !wire["rules"].is_array()) {
        return false;
    }
    std::vector<CanRule> parsed;
    for (const Json& entry : wire["rules"]) {
        if (!entry.is_object() || !entry.contains("display") ||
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
        if (rule.display.empty()) {
            return false;
        }
        for (char c : rule.display) {
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-';
            if (!ok) {
                return false;
            }
        }
        int id = entry["id"].get<int>();
        rule.byte = entry["byte"].get<int>();
        rule.bits = entry["bits"].get<int>();
        rule.set = entry["set"].get<int>();
        rule.clear = entry["clear"].get<int>();
        if (id < 0 || rule.byte < 0 || rule.byte > 7 || rule.bits < 1 || rule.bits > 255 ||
            rule.set < 0 || rule.clear < 0) {
            return false;
        }
        rule.id = static_cast<uint32_t>(id);
        parsed.push_back(rule);
    }
    rules = parsed;
    return true;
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
