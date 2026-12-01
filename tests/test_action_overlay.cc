// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the OEM action-class overlay: table parsing,
// override/fallback resolution, and declared-class merge.
#include <memory>
#include <string>
#include <unordered_map>

#include "a2ui_test.h"
#include "overlay_action_classes.h"

using namespace a2ui;

namespace {

std::shared_ptr<OverlayActionClasses> load(const char* text) {
    std::unordered_map<std::string, ActionClass> table;
    if (!OverlayActionClasses::parse(text, table)) {
        return nullptr;
    }
    return std::make_shared<OverlayActionClasses>(std::move(table));
}

}  // namespace

TEST(validTableParsesAndNormalizes) {
    auto overlay =
        load(R"({"classes": {"pair-phone": "CONSEQUENTIAL", "open-frunk": "SAFE"}})");
    CHECK(overlay != nullptr);
    CHECK(overlay->resolve("pair-phone", std::nullopt) == ActionClass::Consequential);
    CHECK(overlay->resolve("OPEN-FRUNK", std::nullopt) == ActionClass::Safe);
    CHECK_EQ(overlay->knownActions().size(), static_cast<std::size_t>(2));
}

TEST(unlistedFallsBackToBuiltin) {
    auto overlay = load(R"({"classes": {"pair-phone": "SAFE"}})");
    CHECK(overlay != nullptr);
    CHECK(overlay->resolve("purchase", std::nullopt) == ActionClass::Consequential);
    CHECK(overlay->resolve("frobnicate", std::nullopt) == ActionClass::Destructive);
}

TEST(overrideBeatsBuiltinEitherDirection) {
    // The table is operator policy: it can strengthen AND weaken a name.
    // (Weakening is deliberate and auditable, like a permissive rule table.)
    auto overlay = load(R"({"classes": {"purchase": "SAFE"}})");
    CHECK(overlay != nullptr);
    CHECK(overlay->resolve("purchase", std::nullopt) == ActionClass::Safe);
}

TEST(declaredMergesUpwardThroughOverlay) {
    auto overlay = load(R"({"classes": {"pair-phone": "SAFE"}})");
    CHECK(overlay != nullptr);
    CHECK(overlay->resolve("pair-phone", ActionClass::Consequential) ==
          ActionClass::Consequential);
    CHECK(overlay->resolve("purchase", ActionClass::Destructive) == ActionClass::Destructive);
}

TEST(badTablesReject) {
    CHECK(load("not json") == nullptr);
    CHECK(load(R"({})") == nullptr);
    CHECK(load(R"({"classes": []})") == nullptr);
    CHECK(load(R"({"classes": {}})") == nullptr);
    CHECK(load(R"({"classes": {"a": "BOGUS"}})") == nullptr);
    CHECK(load(R"({"classes": {"a": "safe"}})") == nullptr);  // case-sensitive
    CHECK(load(R"({"classes": {"a!": "SAFE"}})") == nullptr);
    CHECK(load(R"({"classes": {"a": "SAFE"}, "extra": 1})") == nullptr);
    CHECK(load(R"({"classes": {"Pair": "SAFE", "pair": "SAFE"}})") == nullptr);
}

A2UI_TEST_MAIN()
