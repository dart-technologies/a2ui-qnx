// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// OEM action-class overlay: program-specific action names loaded from a
// JSON table (--actions PATH) instead of editing the built-in registry.
// Overlay entries override the built-in table per name; unlisted names
// fall back to it (unknown-is-Destructive preserved). Agent-declared
// classes merge exactly as TrustedActionRegistry::classify (most
// restrictive wins), so the overlay can never weaken a declaration.
//
// File shape (see schemas/action-classes-v1.json):
//   {"classes": {"pair-phone": "CONSEQUENTIAL", "open-frunk": "SAFE"}}
// Class names are exact, case-sensitive (actionClassFromString). Any shape
// error rejects the whole file: the daemon refuses to start rather than
// run a weakened policy.
//
// One class serves both paths: it IS-A MessageProcessor::ActionClassResolver
// (hosts install it via setActionClassResolver) and the drive path consults
// it through EndpointContext.
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "action_class.h"
#include "message_processor.h"

namespace a2ui {

class OverlayActionClasses : public MessageProcessor::ActionClassResolver {
  public:
    // Parses a table file. False on any shape error (missing "classes",
    // non-object, empty, bad names, unknown class strings), leaving out
    // untouched. Bounded: at most 1024 entries, names <= 128 chars.
    static bool parse(const std::string& text,
                      std::unordered_map<std::string, ActionClass>& out);

    explicit OverlayActionClasses(std::unordered_map<std::string, ActionClass> table)
        : table_(std::move(table)) {}

    // MessageProcessor::ActionClassResolver: overlay hit, else built-in.
    ActionClass resolve(const std::string& action,
                        std::optional<ActionClass> agentDeclared) override;

    // Overlay names, for audit and tooling. Sorted for stable output.
    std::vector<std::string> knownActions() const;

  private:
    std::unordered_map<std::string, ActionClass> table_;
};

}  // namespace a2ui
