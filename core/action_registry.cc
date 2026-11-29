// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "action_registry.h"

#include <algorithm>

#include "text_util.h"

namespace a2ui {

TrustedActionRegistry::TrustedActionRegistry()
    : table_({
          {"play", ActionClass::Safe},
          {"pause", ActionClass::Safe},
          {"stop", ActionClass::Safe},
          {"resume", ActionClass::Safe},
          {"next", ActionClass::Safe},
          {"previous", ActionClass::Safe},
          {"skip", ActionClass::Safe},
          {"dismiss", ActionClass::Safe},
          {"close", ActionClass::Safe},
          {"scroll", ActionClass::Safe},
          {"mute", ActionClass::Safe},
          {"unmute", ActionClass::Safe},
          {"open", ActionClass::Navigation},
          {"back", ActionClass::Navigation},
          {"navigate", ActionClass::Navigation},
          {"select", ActionClass::Navigation},
          {"expand", ActionClass::Navigation},
          {"collapse", ActionClass::Navigation},
          {"search", ActionClass::TextEntry},
          {"compose", ActionClass::TextEntry},
          {"edit", ActionClass::TextEntry},
          {"rename", ActionClass::TextEntry},
          {"send", ActionClass::Consequential},
          {"call", ActionClass::Consequential},
          {"purchase", ActionClass::Consequential},
          {"buy", ActionClass::Consequential},
          {"share", ActionClass::Consequential},
          {"post", ActionClass::Consequential},
          {"subscribe", ActionClass::Consequential},
          {"checkout", ActionClass::Consequential},
          {"delete", ActionClass::Destructive},
          {"remove", ActionClass::Destructive},
          {"erase", ActionClass::Destructive},
          {"clear", ActionClass::Destructive},
          {"unsubscribe", ActionClass::Destructive},
          {"reset", ActionClass::Destructive},
      }) {}

const TrustedActionRegistry& TrustedActionRegistry::automotive() {
    static const TrustedActionRegistry registry;
    return registry;
}

ActionClass TrustedActionRegistry::classify(const std::optional<std::string>& actionName,
                                            std::optional<ActionClass> agentDeclared) const {
    ActionClass fromTable = ActionClass::Destructive;
    if (actionName.has_value()) {
        auto it = table_.find(lowerAscii(trimAscii(*actionName)));
        if (it != table_.end()) {
            fromTable = it->second;
        }
    }
    if (!agentDeclared.has_value()) {
        return fromTable;
    }
    return mostRestrictive(fromTable, *agentDeclared);
}

std::vector<std::string> TrustedActionRegistry::knownActions() const {
    std::vector<std::string> names;
    names.reserve(table_.size());
    for (const auto& [name, _] : table_) {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

}  // namespace a2ui
