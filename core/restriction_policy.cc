// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "restriction_policy.h"

namespace a2ui {
namespace {

bool isSet(int active, int flag) {
    return (active & flag) != 0;
}

// The glanceable set: what survives FULLY_RESTRICTED. No Image (a dwell
// target) and no List (scrolling is what LIMIT_CONTENT prevents).
ComponentSet glanceable() {
    ComponentSet set;
    set.set(indexOf(ComponentType::Text));
    set.set(indexOf(ComponentType::Icon));
    set.set(indexOf(ComponentType::Row));
    set.set(indexOf(ComponentType::Column));
    set.set(indexOf(ComponentType::Divider));
    set.set(indexOf(ComponentType::Button));
    return set;
}

}  // namespace

ComponentSet allowedComponents(int activeRestrictions) {
    // The composite first, compared with all bits present, to keep its meaning
    // visible.
    if ((activeRestrictions & kFullyRestricted) == kFullyRestricted) {
        return glanceable();
    }

    ComponentSet allowed;
    allowed.set();  // the whole catalog, then subtract

    if (isSet(activeRestrictions, kNoVideo)) {
        // AudioPlayer deliberately survives: audio is not a visual
        // distraction, and muting it is not what this restriction asks for.
        allowed.reset(indexOf(ComponentType::Video));
    }
    if (isSet(activeRestrictions, kNoKeyboard)) {
        allowed.reset(indexOf(ComponentType::TextField));
        allowed.reset(indexOf(ComponentType::DateTimeInput));
    }
    if (isSet(activeRestrictions, kNoFiltering)) {
        allowed.reset(indexOf(ComponentType::TextField));
        allowed.reset(indexOf(ComponentType::ChoicePicker));
    }
    if (isSet(activeRestrictions, kNoSetup)) {
        allowed.reset(indexOf(ComponentType::TextField));
        allowed.reset(indexOf(ComponentType::CheckBox));
        allowed.reset(indexOf(ComponentType::ChoicePicker));
        allowed.reset(indexOf(ComponentType::Slider));
        allowed.reset(indexOf(ComponentType::DateTimeInput));
    }
    if (isSet(activeRestrictions, kLimitContent)) {
        // List survives as a container: what LIMIT_CONTENT bounds is its
        // length, which prune cannot express.
        allowed.reset(indexOf(ComponentType::Video));
        allowed.reset(indexOf(ComponentType::Tabs));
        allowed.reset(indexOf(ComponentType::Modal));
    }

    return allowed;
}

ComponentSet failClosedComponents() {
    return glanceable();
}

bool allowsVoiceTranscription(int activeRestrictions) {
    return !isSet(activeRestrictions, kNoVoiceTranscription);
}

bool allowsListening(int activeRestrictions, bool trustworthy) {
    return trustworthy && allowsVoiceTranscription(activeRestrictions);
}

}  // namespace a2ui
