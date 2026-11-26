// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "action_policy.h"

#include "action_registry.h"
#include "restriction_policy.h"

namespace a2ui {
namespace {

bool isSet(int active, int flag) {
    return (active & flag) != 0;
}

}  // namespace

ActionClass classifyAction(const std::optional<std::string>& actionName,
                            std::optional<ActionClass> agentDeclared) {
    // Single home: the trusted registry owns the table and the
    // unknown-is-Destructive default. This stays the stable call site.
    return TrustedActionRegistry::automotive().classify(actionName, agentDeclared);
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
