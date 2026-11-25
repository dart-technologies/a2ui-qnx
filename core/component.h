// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.model.A2uiComponent: one node of an A2UI surface — a
// catalog component, its text, and its children. Immutable; a pruned copy is a
// new tree rather than a mutation.

#include <optional>
#include <string>
#include <vector>

#include "action_class.h"
#include "component_type.h"

namespace a2ui {

class Component {
 public:
    class Builder;

    ComponentType type() const { return type_; }
    const std::optional<std::string>& id() const { return id_; }
    const std::optional<std::string>& title() const { return title_; }
    const std::optional<std::string>& subtitle() const { return subtitle_; }
    const std::optional<std::string>& action() const { return action_; }
    const std::optional<ActionClass>& actionClass() const { return actionClass_; }
    const std::vector<Component>& children() const { return children_; }

    bool isInteractive() const { return action_.has_value(); }
    bool hasChildren() const { return !children_.empty(); }

    // The phrase a driver would say to invoke this, or nullopt. Defaults to
    // the title, so a tappable control is always speakable.
    std::optional<std::string> voicePhrase() const;

    // The phrase the agent declared, without the title fallback. The pruner
    // clamps this, since clamping the effective value would turn fallbacks
    // into declarations.
    const std::optional<std::string>& declaredVoicePhrase() const { return voicePhrase_; }

    std::string toString() const;

    class Builder {
     public:
        explicit Builder(ComponentType type) : type_(type) {}

        // Copies everything except children from an existing component, so the
        // transforms that rebuild a tree cannot forget a field such as the
        // action.
        Builder& copyPropertiesFrom(const Component& other);
        Builder& setId(std::optional<std::string> id);
        Builder& setTitle(std::optional<std::string> title);
        Builder& setSubtitle(std::optional<std::string> subtitle);
        Builder& setAction(std::optional<std::string> action);
        Builder& setVoicePhrase(std::optional<std::string> voicePhrase);
        Builder& setActionClass(std::optional<ActionClass> actionClass);
        Builder& addChild(Component child);
        Component build() &&;
        Component build() const&;

     private:
        ComponentType type_;
        std::optional<std::string> id_;
        std::optional<std::string> title_;
        std::optional<std::string> subtitle_;
        std::optional<std::string> action_;
        std::optional<std::string> voicePhrase_;
        std::optional<ActionClass> actionClass_;
        std::vector<Component> children_;
    };

 private:
    ComponentType type_;
    std::optional<std::string> id_;
    std::optional<std::string> title_;
    std::optional<std::string> subtitle_;
    std::optional<std::string> action_;
    std::optional<std::string> voicePhrase_;
    std::optional<ActionClass> actionClass_;
    std::vector<Component> children_;
};

}  // namespace a2ui
