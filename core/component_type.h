// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.model.ComponentType: the eighteen components of the
// A2UI v1.0 basic catalog, spelled as the catalog spells them.

#include <bitset>
#include <cstddef>
#include <optional>
#include <string_view>

namespace a2ui {

enum class ComponentType {
    Text,
    Image,
    Icon,
    Video,
    AudioPlayer,
    Row,
    Column,
    List,
    Card,
    Tabs,
    Modal,
    Divider,
    Button,
    TextField,
    CheckBox,
    ChoicePicker,
    Slider,
    DateTimeInput
};

constexpr std::size_t kComponentCount = 18;

// Java's EnumSet<ComponentType>: comparable, copyable, no allocation.
using ComponentSet = std::bitset<kComponentCount>;

constexpr std::string_view kCatalogNames[kComponentCount] = {
    "Text",        "Image",       "Icon",      "Video",      "AudioPlayer",
    "Row",         "Column",      "List",      "Card",       "Tabs",
    "Modal",       "Divider",     "Button",    "TextField",  "CheckBox",
    "ChoicePicker", "Slider",     "DateTimeInput"};

constexpr std::size_t indexOf(ComponentType type) {
    return static_cast<std::size_t>(type);
}

constexpr std::string_view catalogName(ComponentType type) {
    return kCatalogNames[indexOf(type)];
}

// Resolves a catalog name, or nullopt if it is not one of the eighteen; never
// a lenient fallback.
std::optional<ComponentType> fromCatalogName(std::string_view name);

}  // namespace a2ui
