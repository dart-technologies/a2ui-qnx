// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "action_policy.h"

#include <unordered_map>

#include "restriction_policy.h"
#include "text_util.h"

namespace a2ui {
namespace {

// The host's own reading of action names, matched case-insensitively after
// trimming. Kept short: every entry is a name that escapes the fail-closed
// default. (Verbatim from Java, including order.)
const std::unordered_map<std::string, ActionClass>& knownActions() {
    static const auto* table = new std::unordered_map<std::string, ActionClass>{
        {"play", ActionClass::Safe},       {"pause", ActionClass::Safe},
        {"stop", ActionClass::Safe},       {"resume", ActionClass::Safe},
        {"next", ActionClass::Safe},       {"previous", ActionClass::Safe},
        {"skip", ActionClass::Safe},       {"dismiss", ActionClass::Safe},
        {"close", ActionClass::Safe},      {"scroll", ActionClass::Safe},
        {"mute", ActionClass::Safe},       {"unmute", ActionClass::Safe},
        {"open", ActionClass::Navigation}, {"back", ActionClass::Navigation},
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
    };
    return *table;
}

bool isSet(int active, int flag) {
    return (active & flag) != 0;
}

}  // namespace

ActionClass classifyAction(const std::optional<std::string>& actionName,
                            std::optional<ActionClass> agentDeclared) {
    ActionClass fromTable = ActionClass::Consequential;
    if (actionName.has_value()) {
        auto it = knownActions().find(lowerAscii(trimAscii(*actionName)));
        if (it != knownActions().end()) {
            fromTable = it->second;
        }
    }
    if (!agentDeclared.has_value()) {
        return fromTable;
    }
    return mostRestrictive(fromTable, *agentDeclared);
}

Decision decideAction(ActionClass actionClass, int activeRestrictions, bool trustworthy) {
    if (!trustworthy) {
        // No reading: decide as FULLY_RESTRICTED, the harshest state a vehicle
        // can report; anything stricter would be a rule without a safety
        // argument. CONFIRM stays unreachable and TEXT_ENTRY refused.
        return decideAction(actionClass, kFullyRestricted, true);
    }

    if (activeRestrictions == kBaseline) {
        // Stationary, or at least not restricted. Confirmation is real here.
        return isAtLeast(actionClass, ActionClass::Consequential) ? Decision::Confirm
                                                                  : Decision::Allow;
    }

    switch (actionClass) {
        case ActionClass::Safe:
        case ActionClass::Navigation:
            return Decision::Allow;
        case ActionClass::TextEntry:
            // Gated by capability: typing takes the driver's eyes and hands.
            return isSet(activeRestrictions, kNoKeyboard) ? Decision::Refuse : Decision::Allow;
        case ActionClass::Consequential:
        case ActionClass::Destructive:
            // Not CONFIRM. A future class must fail closed the same way, so
            // keep the default arm on REFUSE rather than enumerating.
        default:
            return Decision::Refuse;
    }
}

}  // namespace a2ui
