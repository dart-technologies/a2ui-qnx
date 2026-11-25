// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "action_class.h"

namespace a2ui {

std::optional<ActionClass> actionClassFromString(std::string_view name) {
    if (name == "SAFE") {
        return ActionClass::Safe;
    }
    if (name == "NAVIGATION") {
        return ActionClass::Navigation;
    }
    if (name == "TEXT_ENTRY") {
        return ActionClass::TextEntry;
    }
    if (name == "CONSEQUENTIAL") {
        return ActionClass::Consequential;
    }
    if (name == "DESTRUCTIVE") {
        return ActionClass::Destructive;
    }
    return std::nullopt;
}

}  // namespace a2ui
