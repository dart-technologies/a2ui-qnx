// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "component_type.h"

namespace a2ui {

std::optional<ComponentType> fromCatalogName(std::string_view name) {
    for (std::size_t i = 0; i < kComponentCount; ++i) {
        if (kCatalogNames[i] == name) {
            return static_cast<ComponentType>(i);
        }
    }
    return std::nullopt;
}

}  // namespace a2ui
