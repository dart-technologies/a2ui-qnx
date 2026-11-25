// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Shared builders for the port tests (mirrors the Java test helpers).
#include <initializer_list>
#include <string>

#include "component.h"
#include "component_type.h"

namespace a2ui {

inline ComponentSet setOf(std::initializer_list<ComponentType> types) {
    ComponentSet set;
    for (ComponentType type : types) {
        set.set(indexOf(type));
    }
    return set;
}

inline Component leaf(ComponentType type, const std::string& title = "") {
    Component::Builder builder(type);
    if (!title.empty()) {
        builder.setTitle(title);
    }
    return std::move(builder).build();
}

}  // namespace a2ui
