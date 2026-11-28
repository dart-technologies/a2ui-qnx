// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the CAN rule table: parse validation and frame eval.
#include <cstdint>
#include <string>
#include <vector>

#include "a2ui_test.h"
#include "can_map.h"

using namespace a2ui;

namespace {

const char* kRules = R"({"rules": [
    {"display": "driver", "id": 416, "byte": 1, "bits": 4, "set": 511, "clear": 0},
    {"display": "passenger", "id": 417, "byte": 0, "bits": 1, "set": 511, "clear": 0}
]})";

}  // namespace

TEST(validRulesParse) {
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(kRules, rules));
    CHECK_EQ(rules.size(), static_cast<std::size_t>(2));
    CHECK_EQ(rules[0].display, "driver");
    CHECK_EQ(rules[0].id, 416u);
    CHECK_EQ(rules[0].set, 511);
}

TEST(bitSetYieldsSetMask) {
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(kRules, rules));
    uint8_t data[8] = {0, 0x04, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 416, data, 8, display, mask));
    CHECK_EQ(display, "driver");
    CHECK_EQ(mask, 511);
}

TEST(bitClearYieldsClearMask) {
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(kRules, rules));
    uint8_t data[8] = {0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 416, data, 8, display, mask));
    CHECK_EQ(mask, 0);
}

TEST(idMismatchAndShortFramePostNothing) {
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(kRules, rules));
    uint8_t data[8] = {0, 0x04, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(!ports::evalCanFrame(rules, 999, data, 8, display, mask));
    CHECK(!ports::evalCanFrame(rules, 416, data, 1, display, mask));
    CHECK(!ports::evalCanFrame(rules, 416, nullptr, 8, display, mask));
}

TEST(firstMatchWins) {
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(kRules, rules));
    uint8_t data[8] = {0x01, 0x04, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 417, data, 8, display, mask));
    CHECK_EQ(display, "passenger");
}

TEST(badRulesReject) {
    std::vector<ports::CanRule> rules;
    CHECK(!parseCanRules("not json", rules));
    CHECK(parseCanRules(R"({"rules": []})", rules));  // empty table: matches nothing
    CHECK(rules.empty());
    CHECK(!parseCanRules(R"({"rules": [{"display": "d"})})", rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 8, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 0, "bits": 0, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 0, "bits": 1, "set": -1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "dr\"iver", "id": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "", "id": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
}

A2UI_TEST_MAIN()
