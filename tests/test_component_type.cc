// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of the ComponentType contract (A2uiCatalogContractTest, in part).
#include "a2ui_test.h"
#include "component_type.h"

using namespace a2ui;

TEST(allEighteenRoundTrip) {
    for (std::size_t i = 0; i < kComponentCount; ++i) {
        ComponentType type = static_cast<ComponentType>(i);
        auto resolved = fromCatalogName(catalogName(type));
        CHECK(resolved.has_value());
        CHECK_EQ(static_cast<int>(*resolved), static_cast<int>(type));
    }
}

TEST(catalogSpelling) {
    CHECK_EQ(catalogName(ComponentType::Text), "Text");
    CHECK_EQ(catalogName(ComponentType::AudioPlayer), "AudioPlayer");
    CHECK_EQ(catalogName(ComponentType::TextField), "TextField");
    CHECK_EQ(catalogName(ComponentType::CheckBox), "CheckBox");
    CHECK_EQ(catalogName(ComponentType::ChoicePicker), "ChoicePicker");
    CHECK_EQ(catalogName(ComponentType::DateTimeInput), "DateTimeInput");
}

TEST(unknownNamesResolveToNullopt_neverAFallback) {
    CHECK(!fromCatalogName("Video ").has_value());
    CHECK(!fromCatalogName("video").has_value());
    CHECK(!fromCatalogName("").has_value());
    CHECK(!fromCatalogName("Frobnicate").has_value());
}

A2UI_TEST_MAIN()
