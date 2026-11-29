// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// The single home of action-name -> ActionClass knowledge. Formerly a static
// table inside classifyAction; a registry so the set is enumerable (listSurface
// actions, audit dumps) and the unknown default lives in exactly one place:
// an action the registry never heard of is Destructive, the most severe
// class. (Observably this matches the old Consequential default — both
// Confirm parked and Refuse restricted — but the label now says what an
// unknown action really is.)
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "action_class.h"

namespace a2ui {

class TrustedActionRegistry {
  public:
    static const TrustedActionRegistry& automotive();

    ActionClass classify(const std::optional<std::string>& actionName,
                         std::optional<ActionClass> agentDeclared) const;

    // The known names, for audit and tooling. Sorted for stable output.
    std::vector<std::string> knownActions() const;

  private:
    TrustedActionRegistry();
    std::unordered_map<std::string, ActionClass> table_;
};

}  // namespace a2ui
