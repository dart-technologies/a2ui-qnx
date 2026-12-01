// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "overlay_action_classes.h"

#include <algorithm>

#include "action_registry.h"
#include "bounded_json.h"
#include "text_util.h"

namespace a2ui {

namespace {

bool validName(const std::string& name) {
    if (name.empty() || name.size() > 128) {
        return false;
    }
    for (char c : name) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == ' ' || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool OverlayActionClasses::parse(const std::string& text,
                                 std::unordered_map<std::string, ActionClass>& out) {
    try {
        Json wire = BoundedJsonParser::parse(text);
        if (!wire.is_object() || !wire.contains("classes") ||
            !wire["classes"].is_object() || wire["classes"].empty() ||
            wire["classes"].size() > 1024) {
            return false;
        }
        for (auto it = wire.begin(); it != wire.end(); ++it) {
            if (it.key() != "classes") {
                return false;
            }
        }
        std::unordered_map<std::string, ActionClass> parsed;
        for (auto it = wire["classes"].begin(); it != wire["classes"].end(); ++it) {
            const std::string& name = it.key();
            if (!validName(name) || !it.value().is_string()) {
                return false;
            }
            std::optional<ActionClass> cls = actionClassFromString(it.value().get<std::string>());
            if (!cls.has_value()) {
                return false;
            }
            // Normalized form is the lookup key: two spellings of one name
            // reject as ambiguous rather than shadowing each other.
            std::string key = lowerAscii(trimAscii(name));
            if (key.empty() || !parsed.emplace(key, *cls).second) {
                return false;
            }
        }
        out = std::move(parsed);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

ActionClass OverlayActionClasses::resolve(const std::string& action,
                                           std::optional<ActionClass> agentDeclared) {
    ActionClass base = ActionClass::Destructive;
    auto it = table_.find(lowerAscii(trimAscii(action)));
    if (it != table_.end()) {
        base = it->second;
    } else {
        base = TrustedActionRegistry::automotive().classify(action, std::nullopt);
    }
    // Same merge as TrustedActionRegistry::classify: disagreement resolves
    // upward, so the overlay can never weaken a declaration.
    if (!agentDeclared.has_value()) {
        return base;
    }
    return mostRestrictive(base, *agentDeclared);
}

std::vector<std::string> OverlayActionClasses::knownActions() const {
    std::vector<std::string> names;
    names.reserve(table_.size());
    for (const auto& [name, _] : table_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

}  // namespace a2ui
