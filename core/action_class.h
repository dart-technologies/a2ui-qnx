// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiActionClass: what an action does, ordered
// by consequence, so policy is "nothing above this class".

#include <optional>
#include <string_view>

namespace a2ui {

enum class ActionClass {
    Safe = 0,
    Navigation = 1,
    TextEntry = 2,
    Consequential = 3,
    Destructive = 4,
};

// Explicit severities, not declaration order: reordering must not invert a
// comparison. (Mirrors the Java mSeverity field one to one.)
constexpr int severityOf(ActionClass actionClass) {
    return static_cast<int>(actionClass);
}

constexpr bool isAtLeast(ActionClass actionClass, ActionClass other) {
    return severityOf(actionClass) >= severityOf(other);
}

// The more consequential of two classifications; disagreement resolves
// upward, never down.
constexpr ActionClass mostRestrictive(ActionClass a, ActionClass b) {
    return isAtLeast(a, b) ? a : b;
}

// Java valueOf semantics: exact, case-sensitive, trimmed by the caller.
// Nullopt for anything else (the caller refuses the message).
std::optional<ActionClass> actionClassFromString(std::string_view name);

}  // namespace a2ui
