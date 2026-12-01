// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the shared signal-update parser: every intake (QNX
// resmgr, Linux UDS) parses through this one function.
#include <cstdint>
#include <string>

#include "a2ui_test.h"
#include "json.h"
#include "signal_parse.h"
#include "signal_registry.h"

using namespace a2ui;

namespace {

struct Parsed {
    bool ok = false;
    std::string display;
    int mask = -1;
    RestrictionsSource source = RestrictionsSource::NeverDelivered;
    int maxString = -1;
    int maxItems = -1;
    int maxDepth = -1;
    int64_t staleNs = -1;
};

Parsed parse(const char* text) {
    Parsed out;
    Json wire = Json::parse(text);
    out.ok = parseSignalUpdate(wire, out.display, out.mask, out.source, out.maxString,
                               out.maxItems, out.maxDepth, out.staleNs);
    return out;
}

}  // namespace

TEST(deliveredUpdateParses) {
    Parsed p = parse(R"({"display":"driver","mask":511,"source":"delivered"})");
    CHECK(p.ok);
    CHECK_EQ(p.display, "driver");
    CHECK_EQ(p.mask, 511);
    CHECK(p.source == RestrictionsSource::Delivered);
    CHECK_EQ(p.maxString, 0);
    CHECK_EQ(p.staleNs, 0);
}

TEST(disconnectedAndDemoSourcesMap) {
    Parsed off = parse(R"({"display":"driver","mask":511,"source":"disconnected"})");
    CHECK(off.ok);
    CHECK(off.source == RestrictionsSource::Disconnected);
    Parsed demo = parse(R"({"display":"driver","mask":0,"source":"demo"})");
    CHECK(demo.ok);
    CHECK(demo.source == RestrictionsSource::Demo);
}

TEST(budgetsAndStalenessParse) {
    Parsed p = parse(R"({"display":"d","mask":1,"source":"delivered","maxString":80,)"
                     R"("maxItems":6,"maxDepth":3,"maxStalenessMs":250})");
    CHECK(p.ok);
    CHECK_EQ(p.maxString, 80);
    CHECK_EQ(p.maxItems, 6);
    CHECK_EQ(p.maxDepth, 3);
    CHECK_EQ(p.staleNs, 250000000LL);
}

TEST(missingKeysReject) {
    CHECK(!parse(R"({"mask":1,"source":"delivered"})").ok);
    CHECK(!parse(R"({"display":"d","source":"delivered"})").ok);
    CHECK(!parse(R"({"display":"d","mask":1})").ok);
    CHECK(!parse(R"([])").ok);
}

TEST(wrongTypesReject) {
    CHECK(!parse(R"({"display":7,"mask":1,"source":"delivered"})").ok);
    CHECK(!parse(R"({"display":"d","mask":"511","source":"delivered"})").ok);
    CHECK(!parse(R"({"display":"d","mask":1,"source":3})").ok);
    CHECK(!parse(R"({"display":"d","mask":1,"source":"delivered","maxItems":"6"})").ok);
}

TEST(negativeMaskAndStalenessReject) {
    CHECK(!parse(R"({"display":"d","mask":-1,"source":"delivered"})").ok);
    CHECK(!parse(R"({"display":"d","mask":1,"source":"delivered",)"
                 R"("maxStalenessMs":-5})")
               .ok);
}

TEST(hugeIntegersRejectWithoutThrowing) {
    // is_number_integer does not bound the int range: these must reject,
    // not throw out_of_range past the daemon seams.
    CHECK(!parse(R"({"display":"d","mask":9999999999999,"source":"delivered"})").ok);
    CHECK(!parse(R"({"display":"d","mask":1,"source":"delivered","maxItems":9999999999999})")
               .ok);
}

TEST(unknownSourceRejects) {
    CHECK(!parse(R"({"display":"d","mask":1,"source":"never-delivered"})").ok);
    CHECK(!parse(R"({"display":"d","mask":1,"source":"guest"})").ok);
}

TEST(unknownKeysReject) {
    // A typo'd key (maxitems) must fail loudly, not parse as "uncapped".
    CHECK(!parse(R"({"display":"d","mask":1,"source":"delivered","maxitems":6})").ok);
    CHECK(!parse(R"({"display":"d","mask":1,"source":"delivered","comment":"x"})").ok);
}

A2UI_TEST_MAIN()
