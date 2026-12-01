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
    if (rules.empty()) {
        return;
    }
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

TEST(extendedFlagRidesABool) {
    // Raw flag ids (0x80000001) cannot pass the bounded parser's int32
    // range, so EFF is an explicit bool on a 29-bit id.
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "extended": true, "byte": 0, "bits": 1,)"
        R"( "set": 1, "clear": 0}]})",
        rules));
    if (rules.empty()) {
        CHECK(false);
        return;
    }
    CHECK_EQ(rules[0].id, 0x80000001u);
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 536870912, "byte": 0, "bits": 1,)"
        R"( "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "extended": "yes", "byte": 0, "bits": 1,)"
        R"( "set": 1, "clear": 0}]})",
        rules));
}

TEST(hugeIntegersRejectWithoutThrowing) {
    std::vector<ports::CanRule> rules;
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 9999999999999, "bits": 1,)"
        R"( "set": 1, "clear": 0}]})",
        rules));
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

TEST(unknownKeysReject) {
    // A typo'd key must fail loudly, not parse as a weaker rule. (The
    // optional "extended" bool stays accepted: see extendedFlagRidesABool.)
    std::vector<ports::CanRule> rules;
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 0, "bits": 1,)"
        R"( "set": 1, "clear": 0, "comment": "x"}]})",
        rules));
}

TEST(masksCappedAt511) {
    // The resolve path masks to 9 bits; larger values would silently lose
    // bits at enforce time, so the loader refuses them.
    std::vector<ports::CanRule> rules;
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 0, "bits": 1, "set": 512, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 0, "bits": 1, "set": 1, "clear": 512}]})",
        rules));
    CHECK(parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 0, "bits": 1, "set": 511, "clear": 511}]})",
        rules));
}

TEST(filterSpecsDedupeAndCoverExtended) {
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(
        R"({"rules": [{"display": "a", "id": 416, "byte": 0, "bits": 1, "set": 1, "clear": 0},)"
        R"({"display": "b", "id": 416, "byte": 1, "bits": 2, "set": 1, "clear": 0},)"
        R"({"display": "c", "id": 1, "extended": true, "byte": 0, "bits": 1,)"
        R"( "set": 1, "clear": 0}]})",
        rules));
    // Two rules share id 416: one kernel entry (the kernel ORs entries).
    auto specs = ports::canFilterSpecs(rules);
    CHECK_EQ(specs.size(), static_cast<std::size_t>(2));
    CHECK_EQ(specs[0].first, 416u);
    CHECK_EQ(specs[0].second, 0x7ffu);
    CHECK_EQ(specs[1].first, 0x80000001u);
    CHECK_EQ(specs[1].second, 0x80000000u | 0x1fffffffu);
}

TEST(filterSpecsEmptyMeansDropAll) {
    // No specs: the bridge installs a zero-length CAN_RAW_FILTER, which the
    // kernel honors as drop-all (loop-verified on Linux; no filter at all
    // would deliver everything).
    std::vector<ports::CanRule> rules;
    CHECK(ports::canFilterSpecs(rules).empty());
    CHECK(parseCanRules(R"({"rules": []})", rules));
    CHECK(ports::canFilterSpecs(rules).empty());
}

TEST(displayLengthCappedAt64) {
    std::vector<ports::CanRule> rules;
    std::string ok(64, 'a');
    std::string tooLong(65, 'a');
    CHECK(parseCanRules(
        R"({"rules": [{"display": ")" + ok +
            R"(", "id": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": ")" + tooLong +
            R"(", "id": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
}

A2UI_TEST_MAIN()
