// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the SOME/IP rule table: parse validation and eval.
#include <cstdint>
#include <string>
#include <vector>

#include "a2ui_test.h"
#include "someip_map.h"

using namespace a2ui;

namespace {

const char* kRules = R"({"rules": [
    {"display": "driver", "service": 4660, "instance": 22136,
     "eventgroup": 1, "event": 32769, "byte": 0, "bits": 1,
     "set": 511, "clear": 0}
]})";

}  // namespace

TEST(validRulesParse) {
    std::vector<ports::SomeipRule> rules;
    CHECK(parseSomeipRules(kRules, rules));
    CHECK_EQ(rules.size(), static_cast<std::size_t>(1));
    if (rules.empty()) {
        return;
    }
    CHECK_EQ(rules[0].service, 4660u);
    CHECK_EQ(rules[0].event, 32769u);
}

TEST(bitSetYieldsSetMask) {
    std::vector<ports::SomeipRule> rules;
    CHECK(parseSomeipRules(kRules, rules));
    uint8_t payload[8] = {0x01, 0, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalSomeipEvent(rules, 4660, 22136, 32769, payload, 8, display, mask));
    CHECK_EQ(display, "driver");
    CHECK_EQ(mask, 511);
}

TEST(bitClearYieldsClearMask) {
    std::vector<ports::SomeipRule> rules;
    CHECK(parseSomeipRules(kRules, rules));
    uint8_t payload[8] = {0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalSomeipEvent(rules, 4660, 22136, 32769, payload, 8, display, mask));
    CHECK_EQ(mask, 0);
}

TEST(wrongServiceOrShortPayloadPostsNothing) {
    std::vector<ports::SomeipRule> rules;
    CHECK(parseSomeipRules(kRules, rules));
    uint8_t payload[8] = {0x01, 0, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(!ports::evalSomeipEvent(rules, 4661, 22136, 32769, payload, 8, display, mask));
    CHECK(!ports::evalSomeipEvent(rules, 4660, 22136, 32770, payload, 8, display, mask));
    CHECK(!ports::evalSomeipEvent(rules, 4660, 22136, 32769, nullptr, 8, display, mask));
}

TEST(hugeIntegersRejectWithoutThrowing) {
    std::vector<ports::SomeipRule> rules;
    CHECK(!parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 9999999999999, "instance": 1,)"
        R"( "eventgroup": 1, "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
}

TEST(badRulesReject) {
    std::vector<ports::SomeipRule> rules;
    CHECK(!parseSomeipRules("not json", rules));
    CHECK(!parseSomeipRules(R"({"rules": [{"display": "d"}]})", rules));
    CHECK(!parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 70000, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseSomeipRules(
        R"({"rules": [{"display": "d!", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
}

TEST(unknownKeysReject) {
    // A typo'd key must fail loudly, not parse as a weaker rule.
    std::vector<ports::SomeipRule> rules;
    CHECK(!parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0, "comment": "x"}]})",
        rules));
}

TEST(masksCappedAt511) {
    // The resolve path masks to 9 bits; larger values would silently lose
    // bits at enforce time, so the loader refuses them.
    std::vector<ports::SomeipRule> rules;
    CHECK(!parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 0, "bits": 1, "set": 512, "clear": 0}]})",
        rules));
    CHECK(!parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 512}]})",
        rules));
    CHECK(parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 0, "bits": 1, "set": 511, "clear": 511}]})",
        rules));
}

TEST(displayLengthCappedAt64) {
    std::vector<ports::SomeipRule> rules;
    std::string ok(64, 'a');
    std::string tooLong(65, 'a');
    CHECK(parseSomeipRules(
        R"({"rules": [{"display": ")" + ok +
            R"(", "service": 1, "instance": 1, "eventgroup": 1,)"
            R"( "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseSomeipRules(
        R"({"rules": [{"display": ")" + tooLong +
            R"(", "service": 1, "instance": 1, "eventgroup": 1,)"
            R"( "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
}

A2UI_TEST_MAIN()
