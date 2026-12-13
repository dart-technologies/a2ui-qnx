// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiPruner: applies `action: prune` to a
// component tree. A disallowed component is removed with its whole subtree;
// re-parenting a pruned Modal's children would show content meant to stay
// behind an interaction.

#include <optional>
#include <string_view>

#include "component.h"
#include "component_type.h"
#include "value_limits.h"

namespace a2ui {

// Returns a copy containing only allowed types, omitting the excluded id if
// supplied. Returns nullopt if the root itself is pruned.
std::optional<Component> pruneTree(const Component& component, const ComponentSet& allowed,
                                   std::optional<std::string_view> excludedId = std::nullopt);

// Applies ValueLimits to an already-pruned tree (prune first, or the budget is
// spent on components about to be dropped). Returns the limited tree, or
// nullopt if the limits exclude even the root.
std::optional<Component> applyLimits(const Component& component, const ValueLimits& limits);

// Counts the components of a given type in a tree.
int countOfType(const Component* component, ComponentType type);

}  // namespace a2ui
