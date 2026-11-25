// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiActionPolicy: whether an action may run,
// given what it does and what the vehicle is doing.
//
// Under restriction there is no confirmation, only refusal: a dialog at speed
// doubles the glances. A confirmation is decided again when answered.

#include <optional>
#include <string>

#include "action_class.h"

namespace a2ui {

enum class Decision {
    Allow,
    // Ask the driver first. Reachable only when the vehicle is not restricting.
    Confirm,
    // Do not run it, and do not offer a way to.
    Refuse,
};

// Classifies an action, taking the agent's declaration into account only as
// an upgrade: a declared downgrade would let the sender choose its own policy.
// Unrecognised (and null/empty) names are consequential, not safe.
ActionClass classifyAction(const std::optional<std::string>& actionName,
                            std::optional<ActionClass> agentDeclared);

// Decides an action against the current vehicle state. `trustworthy == false`
// decides as FULLY_RESTRICTED, the harshest state a vehicle can report.
Decision decideAction(ActionClass actionClass, int activeRestrictions, bool trustworthy);

}  // namespace a2ui
