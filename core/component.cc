// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "component.h"

#include <sstream>

namespace a2ui {

std::optional<std::string> Component::voicePhrase() const {
    if (!isInteractive()) {
        return std::nullopt;
    }
    if (voicePhrase_.has_value()) {
        return voicePhrase_;
    }
    return title_;
}

std::string Component::toString() const {
    std::ostringstream out;
    out << catalogName(type_);
    if (title_.has_value()) {
        out << "(" << *title_ << ")";
    }
    if (!children_.empty()) {
        out << "[";
        bool first = true;
        for (const Component& child : children_) {
            if (!first) {
                out << ", ";
            }
            first = false;
            out << child.toString();
        }
        out << "]";
    }
    return out.str();
}

Component::Builder& Component::Builder::copyPropertiesFrom(const Component& other) {
    id_ = other.id_;
    title_ = other.title_;
    subtitle_ = other.subtitle_;
    action_ = other.action_;
    voicePhrase_ = other.voicePhrase_;
    actionClass_ = other.actionClass_;
    return *this;
}

Component::Builder& Component::Builder::setId(std::optional<std::string> id) {
    id_ = std::move(id);
    return *this;
}

Component::Builder& Component::Builder::setTitle(std::optional<std::string> title) {
    title_ = std::move(title);
    return *this;
}

Component::Builder& Component::Builder::setSubtitle(std::optional<std::string> subtitle) {
    subtitle_ = std::move(subtitle);
    return *this;
}

Component::Builder& Component::Builder::setAction(std::optional<std::string> action) {
    action_ = std::move(action);
    return *this;
}

Component::Builder& Component::Builder::setVoicePhrase(std::optional<std::string> voicePhrase) {
    voicePhrase_ = std::move(voicePhrase);
    return *this;
}

Component::Builder& Component::Builder::setActionClass(std::optional<ActionClass> actionClass) {
    actionClass_ = actionClass;
    return *this;
}

Component::Builder& Component::Builder::addChild(Component child) {
    children_.push_back(std::move(child));
    return *this;
}

Component Component::Builder::build() && {
    Component out;
    out.type_ = type_;
    out.id_ = std::move(id_);
    out.title_ = std::move(title_);
    out.subtitle_ = std::move(subtitle_);
    out.action_ = std::move(action_);
    out.voicePhrase_ = std::move(voicePhrase_);
    out.actionClass_ = actionClass_;
    out.children_ = std::move(children_);
    return out;
}

Component Component::Builder::build() const& {
    Component out;
    out.type_ = type_;
    out.id_ = id_;
    out.title_ = title_;
    out.subtitle_ = subtitle_;
    out.action_ = action_;
    out.voicePhrase_ = voicePhrase_;
    out.actionClass_ = actionClass_;
    out.children_ = children_;
    return out;
}

}  // namespace a2ui
