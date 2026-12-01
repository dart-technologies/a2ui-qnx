// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "handoff.h"

#include "action_policy.h"
#include "pruner.h"

namespace a2ui {
namespace {

int countTree(const Component* component) {
    if (component == nullptr) {
        return 0;
    }
    int n = 1;
    for (const Component& child : component->children()) {
        n += countTree(&child);
    }
    return n;
}

// Prune by type, then bound by value. Both sides start from the same tree.
std::optional<Component> renderHandoff(const Component& projected, const HandoffEndpoint& endpoint) {
    std::optional<Component> pruned = pruneTree(projected, endpoint.allowed);
    if (!pruned.has_value()) {
        return std::nullopt;
    }
    return applyLimits(*pruned, endpoint.limits);
}

void collectDecisions(const Component* node, const HandoffEndpoint& endpoint,
                      std::map<std::string, Decision>& out) {
    if (node == nullptr) {
        return;
    }
    auto id = node->id();
    if (node->isInteractive() && id.has_value()) {
        // The same classify() both hosts' binders use, decided again per display.
        out[*id] = decideAction(classifyAction(node->action(), node->actionClass()),
                                endpoint.activeRestrictions, endpoint.trustworthy);
    }
    for (const Component& child : node->children()) {
        collectDecisions(&child, endpoint, out);
    }
}

}  // namespace

std::set<std::string> HandoffResult::redecided() const {
    std::set<std::string> out;
    for (const auto& [id, decision] : decisionsAtSource) {
        auto it = decisionsAtDestination.find(id);
        if (it != decisionsAtDestination.end() && it->second != decision) {
            out.insert(id);
        }
    }
    return out;
}

int HandoffResult::netComponentsRemoved() const {
    int atSourceCount = atSource.has_value() ? countTree(&*atSource) : 0;
    int atDestinationCount = atDestination.has_value() ? countTree(&*atDestination) : 0;
    return atSourceCount - atDestinationCount;
}

HandoffResult reprojectHandoff(const Component& projected, const HandoffEndpoint& source,
                               const HandoffEndpoint& destination) {
    std::optional<Component> atSource = renderHandoff(projected, source);
    std::optional<Component> atDestination = renderHandoff(projected, destination);
    HandoffResult result;
    result.atSource = std::move(atSource);
    result.atDestination = std::move(atDestination);
    // Pairing the destination's tree with the source's state compiles; keep
    // the two decide() calls adjacent so review catches a swap.
    collectDecisions(result.atSource.has_value() ? &*result.atSource : nullptr, source,
                     result.decisionsAtSource);
    collectDecisions(result.atDestination.has_value() ? &*result.atDestination : nullptr,
                     destination, result.decisionsAtDestination);
    return result;
}

}  // namespace a2ui
