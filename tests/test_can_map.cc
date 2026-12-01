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

TEST(matchingRulesOrTheirOutputs) {
    // Two rules, one id: bit decomposition composes by OR (0x001 | 0x100).
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(
        R"({"rules": [{"display": "d", "id": 9, "byte": 0, "bits": 1,)"
        R"( "set": 1, "clear": 0},)"
        R"({"display": "d", "id": 9, "byte": 1, "bits": 128,)"
        R"( "set": 256, "clear": 0}]})",
        rules));
    uint8_t both[8] = {0x01, 0x80, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 9, both, 8, display, mask));
    CHECK_EQ(display, "d");
    CHECK_EQ(mask, 0x101);
    uint8_t one[8] = {0x01, 0x00, 0, 0, 0, 0, 0, 0};
    CHECK(ports::evalCanFrame(rules, 9, one, 8, display, mask));
    CHECK_EQ(mask, 0x001);
}

TEST(firstDisplayWinsAcrossDisplays) {
    // Same id feeding two displays: the first match names the display and
    // only its rules compose (documented limitation, unchanged behavior).
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(
        R"({"rules": [{"display": "a", "id": 9, "byte": 0, "bits": 1,)"
        R"( "set": 1, "clear": 0},)"
        R"({"display": "b", "id": 9, "byte": 0, "bits": 1,)"
        R"( "set": 2, "clear": 0}]})",
        rules));
    uint8_t data[8] = {0x01, 0, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 9, data, 8, display, mask));
    CHECK_EQ(display, "a");
    CHECK_EQ(mask, 1);
}

TEST(thresholdComparesBigEndian) {
    // Pure-threshold rule (no bits/byte): u16 BE at offset >= ge.
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(
        R"({"rules": [{"display": "d", "id": 9,)"
        R"( "threshold": {"offset": 1, "width": 2, "ge": 30},)"
        R"( "set": 511, "clear": 0}]})",
        rules));
    uint8_t fast[8] = {0x00, 0x00, 0x20, 0, 0, 0, 0, 0};  // 32 >= 30
    uint8_t slow[8] = {0x00, 0x00, 0x10, 0, 0, 0, 0, 0};  // 16 < 30
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 9, fast, 8, display, mask));
    CHECK_EQ(mask, 511);
    CHECK(ports::evalCanFrame(rules, 9, slow, 8, display, mask));
    CHECK_EQ(mask, 0);
    // Short frame: threshold past the end skips the rule entirely.
    CHECK(!ports::evalCanFrame(rules, 9, fast, 2, display, mask));
}

TEST(thresholdAndsWithBits) {
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(
        R"({"rules": [{"display": "d", "id": 9, "byte": 0, "bits": 1,)"
        R"( "threshold": {"offset": 1, "width": 1, "ge": 10},)"
        R"( "set": 7, "clear": 0}]})",
        rules));
    uint8_t both[8] = {0x01, 20, 0, 0, 0, 0, 0, 0};
    uint8_t bitOnly[8] = {0x01, 5, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 9, both, 8, display, mask));
    CHECK_EQ(mask, 7);
    CHECK(ports::evalCanFrame(rules, 9, bitOnly, 8, display, mask));
    CHECK_EQ(mask, 0);
}

TEST(fdByteRangeEvaluates) {
    // Byte 60 on a 64-byte CAN-FD payload.
    std::vector<ports::CanRule> rules;
    CHECK(parseCanRules(
        R"({"rules": [{"display": "d", "id": 9, "byte": 60, "bits": 1,)"
        R"( "set": 9, "clear": 0}]})",
        rules));
    uint8_t fd[64] = {0};
    fd[60] = 0x01;
    std::string display;
    int mask = -1;
    CHECK(ports::evalCanFrame(rules, 9, fd, 64, display, mask));
    CHECK_EQ(mask, 9);
    CHECK(!ports::evalCanFrame(rules, 9, fd, 8, display, mask));
}

TEST(ruleShapeRejects) {
    std::vector<ports::CanRule> rules;
    // Neither test present.
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "set": 1, "clear": 0}]})", rules));
    // Bits without byte.
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
    // Explicit bits: 0 (absence means no bit test).
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 0, "bits": 0, "set": 1, "clear": 0}]})",
        rules));
    // Byte past CAN-FD range.
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1, "byte": 64, "bits": 1, "set": 1, "clear": 0}]})",
        rules));
    // Threshold malformations.
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1,)"
        R"( "threshold": {"offset": 0, "width": 3, "ge": 1}, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1,)"
        R"( "threshold": {"offset": 0, "width": 1, "ge": 300}, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1,)"
        R"( "threshold": {"offset": 64, "width": 1, "ge": 1}, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1,)"
        R"( "threshold": {"offset": 0, "width": 1}, "set": 1, "clear": 0}]})",
        rules));
    CHECK(!parseCanRules(
        R"({"rules": [{"display": "d", "id": 1,)"
        R"( "threshold": {"offset": 0, "width": 1, "ge": 1, "le": 9},)"
        R"( "set": 1, "clear": 0}]})",
        rules));
}

TEST(badRulesReject) {
    std::vector<ports::CanRule> rules;
    CHECK(!parseCanRules("not json", rules));
    CHECK(parseCanRules(R"({"rules": []})", rules));  // empty table: matches nothing
    CHECK(rules.empty());
    CHECK(!parseCanRules(R"({"rules": [{"display": "d"})})", rules));
    // (Byte-range rejects moved to ruleShapeRejects; byte 8 is valid now.)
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
