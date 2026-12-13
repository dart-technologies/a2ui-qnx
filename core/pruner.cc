// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "pruner.h"

#include "text_util.h"

namespace a2ui {
namespace {

// Types that only arrange other components and do not consume the content-item
// budget; AAOS counts browsable items, not layout nodes.
bool isLayoutOnly(ComponentType type) {
    return type == ComponentType::Row || type == ComponentType::Column ||
           type == ComponentType::Divider;
}

// `say “` plus the closing quote.
constexpr int kVoiceHintOverhead = 6;

std::optional<Component> limitTree(const Component& component, const ValueLimits& limits, int depth,
                                   int& itemsUsed);

std::optional<std::string> limitedVoicePhrase(const Component& component, int maxStringLength) {
    if (maxStringLength == ValueLimits::kUnlimited) {
        return component.declaredVoicePhrase();
    }
    if (!component.isInteractive()) {
        auto declared = component.declaredVoicePhrase();
        if (!declared.has_value()) {
            return std::nullopt;
        }
        return truncateUtf8(*declared, maxStringLength);
    }
    std::optional<std::string> phrase = component.voicePhrase();
    if (!phrase.has_value()) {
        return std::nullopt;
    }
    int phraseBudget = maxStringLength - kVoiceHintOverhead;
    if (phraseBudget < 0) {
        phraseBudget = 0;
    }
    return truncateUtf8(*phrase, phraseBudget);
}

std::optional<Component> limitTree(const Component& component, const ValueLimits& limits, int depth,
                                   int& itemsUsed) {
    if (depth > limits.maxContentDepth()) {
        return std::nullopt;
    }
    if (!isLayoutOnly(component.type())) {
        if (itemsUsed >= limits.maxContentItems()) {
            return std::nullopt;
        }
        ++itemsUsed;
    }

    // Copy first, then override the fields this transform actually changes.
    // Listing the preserved fields by hand here is how an action silently
    // disappears from a pruned tree.
    Component::Builder builder(component.type());
    builder.copyPropertiesFrom(component);
    if (auto title = component.title(); title.has_value()) {
        builder.setTitle(truncateUtf8(*title, limits.maxStringLength()));
    }
    if (auto subtitle = component.subtitle(); subtitle.has_value()) {
        builder.setSubtitle(truncateUtf8(*subtitle, limits.maxStringLength()));
    }
    // voicePhrase is agent text shown as a "say ..." hint, so it is clamped
    // too. The declared phrase, not the effective one, which falls back to
    // the (truncated) title.
    builder.setVoicePhrase(limitedVoicePhrase(component, limits.maxStringLength()));
    // Pre-order, so the budget is spent nearest the top and survivors do not
    // depend on traversal order.
    for (const Component& child : component.children()) {
        std::optional<Component> limited = limitTree(child, limits, depth + 1, itemsUsed);
        if (limited.has_value()) {
            builder.addChild(std::move(*limited));
        }
    }
    return builder.build();
}

}  // namespace

std::optional<Component> pruneTree(const Component& component, const ComponentSet& allowed,
                                   std::optional<std::string_view> excludedId) {
    if (!allowed.test(indexOf(component.type())) ||
        (excludedId && component.id() && *excludedId == *component.id())) {
        return std::nullopt;
    }
    Component::Builder builder(component.type());
    builder.copyPropertiesFrom(component);
    for (const Component& child : component.children()) {
        std::optional<Component> prunedChild = pruneTree(child, allowed, excludedId);
        if (prunedChild.has_value()) {
            builder.addChild(std::move(*prunedChild));
        }
    }
    return builder.build();
}

std::optional<Component> applyLimits(const Component& component, const ValueLimits& limits) {
    int itemsUsed = 0;
    return limitTree(component, limits, 1, itemsUsed);
}

int countOfType(const Component* component, ComponentType type) {
    if (component == nullptr) {
        return 0;
    }
    int count = component->type() == type ? 1 : 0;
    for (const Component& child : component->children()) {
        count += countOfType(&child, type);
    }
    return count;
}

}  // namespace a2ui
