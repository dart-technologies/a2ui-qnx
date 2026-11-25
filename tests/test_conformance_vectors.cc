// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Vector replay: every automotive.yaml prune case against the C++ policy.
// Port of A2uiCatalogContractTest + the handoff/pruner cases it drives.
// Usage: test_conformance_vectors <conformance.json> (built by CMake).
#include <algorithm>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "a2ui_test.h"
#include "component.h"
#include "handoff.h"
#include "json.h"
#include "pruner.h"
#include "restriction_policy.h"
#include "test_helpers.h"
#include "value_limits.h"

using namespace a2ui;

namespace {

Json gSuite;
const char* kPath = nullptr;

std::vector<std::string> sortedNames(const ComponentSet& set) {
    std::vector<std::string> names;
    for (std::size_t i = 0; i < kComponentCount; ++i) {
        if (set.test(i)) {
            names.emplace_back(catalogName(static_cast<ComponentType>(i)));
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::vector<std::string> sortedJsonStrings(const Json& array) {
    std::vector<std::string> names;
    for (const Json& entry : array) {
        names.push_back(entry.get<std::string>());
    }
    std::sort(names.begin(), names.end());
    return names;
}

const Json* findCase(const std::string& name) {
    for (const Json& entry : gSuite["cases"]) {
        if (entry["name"].get<std::string>() == name) {
            return &entry;
        }
    }
    return nullptr;
}

void checkMaskCase(const std::string& name, int mask) {
    const Json* entry = findCase(name);
    CHECK(entry != nullptr);
    if (entry == nullptr) {
        return;
    }
    CHECK_EQ(sortedNames(allowedComponents(mask)), sortedJsonStrings((*entry)["allowed"]));
}

}  // namespace

TEST(conformanceFileLoads) {
    CHECK(kPath != nullptr);
    std::ifstream input(kPath);
    CHECK(input.good());
    input >> gSuite;
    CHECK_EQ(gSuite["cases"].size(), 12u);
}

TEST(enumCoversExactlyTheCatalogTheSuiteDeclares) {
    for (const Json& entry : gSuite["cases"]) {
        std::vector<std::string> catalog;
        for (const Json& name : entry["catalog"]) {
            catalog.push_back(name.get<std::string>());
        }
        CHECK_EQ(catalog.size(), kComponentCount);
        for (const std::string& name : catalog) {
            CHECK(fromCatalogName(name).has_value());
        }
    }
}

TEST(levelCasesMatchTheSuite) {
    checkMaskCase("test_automotive_baseline_allows_full_catalog", kBaseline);
    checkMaskCase("test_automotive_no_video_drops_video_only", kNoVideo);
    checkMaskCase("test_automotive_no_keyboard_drops_text_entry", kNoKeyboard);
    checkMaskCase("test_automotive_no_filtering_drops_search_affordances", kNoFiltering);
    checkMaskCase("test_automotive_no_setup_drops_configuration_components", kNoSetup);
    checkMaskCase("test_automotive_limit_content_drops_deep_navigation", kLimitContent);
    checkMaskCase("test_automotive_fully_restricted_prunes_to_glanceable_set", kFullyRestricted);
    checkMaskCase("test_automotive_passenger_display_unrestricted_while_moving", kBaseline);
    checkMaskCase("test_automotive_rear_display_allows_video_with_audio", kBaseline);
}

TEST(unknownDrivingStateFailsClosed) {
    const Json* entry = findCase("test_automotive_driving_state_unknown_fails_closed");
    CHECK(entry != nullptr);
    CHECK_EQ(sortedNames(failClosedComponents()), sortedJsonStrings((*entry)["allowed"]));
}

TEST(surfaceReprunedForDestinationDisplay) {
    // Composed for the passenger (full catalog), rendered for the driver.
    Component::Builder column(ComponentType::Column);
    column.addChild(leaf(ComponentType::Video, "trailer"));
    column.addChild(leaf(ComponentType::Text, "title"));
    Component projected = std::move(column).build();
    HandoffEndpoint passenger =
        HandoffEndpoint::of(allowedComponents(kBaseline), ValueLimits::unrestricted(), kBaseline,
                            true);
    HandoffEndpoint driver =
        HandoffEndpoint::of(allowedComponents(kFullyRestricted), ValueLimits::failClosed(),
                            kFullyRestricted, true);
    HandoffResult result = reprojectHandoff(projected, passenger, driver);
    const Json* entry = findCase("test_automotive_surface_repruned_for_destination_display");
    CHECK(entry != nullptr);
    CHECK(result.atDestination.has_value());
    // Destination shows only Text (Video pruned); collect its rendered types.
    std::vector<std::string> rendered;
    std::function<void(const Component&)> walk = [&](const Component& node) {
        rendered.emplace_back(catalogName(node.type()));
        for (const Component& child : node.children()) {
            walk(child);
        }
    };
    walk(*result.atDestination);
    std::sort(rendered.begin(), rendered.end());
    for (const std::string& type : rendered) {
        bool allowed = false;
        for (const Json& name : (*entry)["allowed"]) {
            allowed = allowed || name.get<std::string>() == type;
        }
        CHECK(allowed);
    }
}

TEST(outOfCatalogComponentIsNotReintroduced) {
    const Json* entry = findCase("test_automotive_out_of_catalog_component_is_not_reintroduced");
    CHECK(entry != nullptr);
    ComponentSet allowed;
    for (const Json& name : (*entry)["allowed"]) {
        auto type = fromCatalogName(name.get<std::string>());
        CHECK(type.has_value());
        allowed.set(indexOf(*type));
    }
    // Asking for Video on a fully-restricted surface must not reintroduce it.
    auto pruned = pruneTree(leaf(ComponentType::Video, "clip"), allowed);
    CHECK(!pruned.has_value());
    CHECK(!fromCatalogName("Frobnicate").has_value());
}

int main(int argc, char** argv) {
    if (argc > 1) {
        kPath = argv[1];
    }
    return ::a2ui_test::runAll();
}
