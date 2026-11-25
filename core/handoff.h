// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiHandoff: moves a surface between displays
// by re-projecting it from protocol state and re-deciding its actions against
// each display's own state, never by forwarding a pruned tree or decisions.

#include <map>
#include <optional>
#include <set>
#include <string>

#include "action_policy.h"
#include "component.h"
#include "component_type.h"
#include "value_limits.h"

namespace a2ui {

// Everything one display decides with: allowed types, value budget and
// vehicle state. Bundled so a destination's allowed set cannot be paired with
// the source's restriction bits.
struct HandoffEndpoint {
    ComponentSet allowed;
    ValueLimits limits = ValueLimits::unrestricted();
    int activeRestrictions = 0;
    bool trustworthy = false;

    static HandoffEndpoint of(ComponentSet allowed, ValueLimits limits, int activeRestrictions,
                              bool trustworthy) {
        HandoffEndpoint endpoint;
        endpoint.allowed = allowed;
        endpoint.limits = limits;
        endpoint.activeRestrictions = activeRestrictions;
        endpoint.trustworthy = trustworthy;
        return endpoint;
    }
};

// What each display renders for the same surface, what it will permit, and
// what the move cost. Decision maps are std::map (sorted by id); Java uses
// insertion-ordered maps, but no assertion depends on the order.
struct HandoffResult {
    std::optional<Component> atSource;
    std::optional<Component> atDestination;
    std::map<std::string, Decision> decisionsAtSource;
    std::map<std::string, Decision> decisionsAtDestination;

    // Component ids present on both displays whose decision differs. Empty
    // after a handoff between displays in different states means decisions
    // travelled instead of being retaken.
    std::set<std::string> redecided() const;

    // Components the destination removed relative to the source. Negative when
    // the destination is less restricted, which a forwarding implementation
    // could never report.
    int netComponentsRemoved() const;
};

// Projects one surface for two displays independently, and decides its
// actions twice. No overload omits the destination's vehicle state, so actions
// cannot skip re-decision. `projected` is the surface projected from retained
// protocol state, never a pruned tree.
HandoffResult reprojectHandoff(const Component& projected, const HandoffEndpoint& source,
                               const HandoffEndpoint& destination);

}  // namespace a2ui
