// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the SOME/IP rule table: parse validation and eval.
#include <cstdint>
#include <string>
#include <thread>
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

TEST(matchingRulesOrTheirOutputs) {
    std::vector<ports::SomeipRule> rules;
    CHECK(parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 0, "bits": 1, "set": 1, "clear": 0},)"
        R"({"display": "d", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "byte": 1, "bits": 128, "set": 256, "clear": 0}]})",
        rules));
    uint8_t payload[8] = {0x01, 0x80, 0, 0, 0, 0, 0, 0};
    std::string display;
    int mask = -1;
    CHECK(ports::evalSomeipEvent(rules, 1, 1, 1, payload, 8, display, mask));
    CHECK_EQ(mask, 0x101);
}

TEST(thresholdComparesBigEndian) {
    std::vector<ports::SomeipRule> rules;
    CHECK(parseSomeipRules(
        R"({"rules": [{"display": "d", "service": 1, "instance": 1, "eventgroup": 1,)"
        R"( "event": 1, "threshold": {"offset": 0, "width": 2, "ge": 1000},)"
        R"( "set": 511, "clear": 0}]})",
        rules));
    uint8_t hi[8] = {0x04, 0x00, 0, 0, 0, 0, 0, 0};  // 1024 >= 1000
    uint8_t lo[8] = {0x03, 0x00, 0, 0, 0, 0, 0, 0};  // 768 < 1000
    std::string display;
    int mask = -1;
    CHECK(ports::evalSomeipEvent(rules, 1, 1, 1, hi, 8, display, mask));
    CHECK_EQ(mask, 511);
    CHECK(ports::evalSomeipEvent(rules, 1, 1, 1, lo, 8, display, mask));
    CHECK_EQ(mask, 0);
}

TEST(ruleShapeRejects) {
    std::vector<ports::SomeipRule> rules;
    auto base = [](const std::string& extra) {
        return std::string(R"({"rules": [{"display": "d", "service": 1, "instance": 1,)"
                           R"( "eventgroup": 1, "event": 1, )") +
               extra + R"(, "set": 1, "clear": 0}]})";
    };
    CHECK(!parseSomeipRules(base(R"("byte": 0)"), rules));  // neither test
    CHECK(!parseSomeipRules(base(R"("bits": 1)"), rules));  // bits w/o byte
    CHECK(!parseSomeipRules(base(R"("byte": 64, "bits": 1)"), rules));
    CHECK(!parseSomeipRules(
        base(R"("threshold": {"offset": 0, "width": 4, "ge": 1})"), rules));
    CHECK(!parseSomeipRules(
        base(R"("threshold": {"offset": 0, "width": 2, "ge": 70000})"), rules));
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

TEST(postStateSuppressesRepeats) {
    ports::DisplayPostState state;
    ports::DisplayPostState::Claim first = state.claim("driver", 5);
    CHECK(first.changed);
    CHECK(!first.known);
    CHECK_EQ(first.epoch, 0ULL);
    state.commit("driver", first.epoch, 5);
    ports::DisplayPostState::Claim repeat = state.claim("driver", 5);
    CHECK(!repeat.changed);
    CHECK(repeat.known);
    CHECK(state.claim("driver", 6).changed);
}

TEST(postStateDownDefeatsStaleCommits) {
    // The delivered-after-disconnected race: a claim from before the outage
    // must neither post (bridge re-checks the epoch) nor commit.
    ports::DisplayPostState state;
    state.commit("driver", state.claim("driver", 5).epoch, 5);
    uint64_t beforeDown = state.epoch("driver");
    state.markDown("driver");
    CHECK_EQ(state.epoch("driver"), beforeDown + 1);
    state.commit("driver", beforeDown, 5);  // stale: ignored
    ports::DisplayPostState::Claim after = state.claim("driver", 5);
    CHECK(!after.known);
    CHECK(after.changed);  // re-offered value posts even if equal
    CHECK(state.snapshot().empty());
}

TEST(postStateSnapshotCoversKnownOnly) {
    ports::DisplayPostState state;
    state.commit("a", state.claim("a", 1).epoch, 1);
    state.commit("b", state.claim("b", 2).epoch, 2);
    state.markDown("a");
    auto snapshot = state.snapshot();
    CHECK_EQ(snapshot.size(), static_cast<std::size_t>(1));
    if (!snapshot.empty()) {
        CHECK_EQ(snapshot[0].display, "b");
        CHECK_EQ(snapshot[0].mask, 2);
        CHECK_EQ(snapshot[0].epoch, state.epoch("b"));
    }
}

TEST(postStateConcurrentHammer) {
    // Event callbacks, availability flaps, and the refresh tick share one
    // state: hammer all five methods, then require internal consistency.
    ports::DisplayPostState state;
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&state, t]() {
            std::string display = "d" + std::to_string(t);
            for (int i = 0; i < 500; ++i) {
                auto claim = state.claim(display, i);
                if (i % 7 == 0) {
                    state.markDown(display);
                } else if (claim.changed) {
                    state.commit(display, claim.epoch, i);
                }
                state.epoch(display);
                state.snapshot();
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    for (const auto& entry : state.snapshot()) {
        CHECK_EQ(entry.epoch, state.epoch(entry.display));
    }
}

A2UI_TEST_MAIN()
