// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for BoundedJsonParser: every budget trips exactly where set.
#include <string>

#include "a2ui_test.h"
#include "bounded_json.h"
#include "protocol_exception.h"

using namespace a2ui;

namespace {

bool rejects(const std::string& input, const JsonLimits& limits = JsonLimits()) {
    try {
        BoundedJsonParser::parse(input, limits);
    } catch (const ProtocolException& e) {
        return e.category() == ProtocolCategory::Malformed;
    } catch (const nlohmann::detail::exception&) {
        return true;  // invalid JSON syntax also fails closed
    }
    return false;
}

}  // namespace

TEST(roundTripSmallPayload) {
    Json out = BoundedJsonParser::parse(R"({"a": [1, "two", null, true]})");
    CHECK_EQ(out["a"][1].get<std::string>(), "two");
}

TEST(nestedObjectsKeepTheirKeys) {
    // Regression: an early handler kept one pending key, so a nested
    // object's keys clobbered its parent's ("components" vanished).
    Json out = BoundedJsonParser::parse(
        R"({"surfaceId": "s", "components": [{"id": "x"}], "snapshot": {"mask": 0}})");
    CHECK_EQ(out["surfaceId"].get<std::string>(), "s");
    CHECK_EQ(out["components"][0]["id"].get<std::string>(), "x");
    CHECK_EQ(out["snapshot"]["mask"].get<int>(), 0);
}

TEST(oversizePayloadRejects) {
    JsonLimits limits;
    limits.maxBytes = 16;
    CHECK(rejects(R"({"a": "way too long for sixteen bytes"})", limits));
}

TEST(deepNestingRejects) {
    std::string open(40, '[');
    std::string close(40, ']');
    CHECK(rejects(open + close));  // default maxDepth 32
    JsonLimits generous;
    generous.maxDepth = 64;
    CHECK(!rejects(open + close, generous));
}

TEST(duplicateKeyRejects) {
    CHECK(rejects(R"({"a": 1, "a": 2})"));
    CHECK(!rejects(R"({"a": 1, "b": 2})"));
}

TEST(rawNulRejectsWithoutRejectingEscapedNul) {
    std::string input = R"({"op":"invoke","action":"checkout"})";
    input.push_back('\0');
    CHECK(rejects(input));
    CHECK(rejects(input + "{}"));
    CHECK_EQ(BoundedJsonParser::parse(R"({"a":"\u0000"})")["a"].get<std::string>(),
             std::string(1, '\0'));
}

TEST(longStringRejects) {
    JsonLimits limits;
    limits.maxStringBytes = 8;
    CHECK(rejects(R"({"a": "123456789"})", limits));
    CHECK(rejects(R"({"123456789": 1})", limits));
}

TEST(tooManyKeysRejects) {
    JsonLimits limits;
    limits.maxKeysPerObject = 2;
    CHECK(rejects(R"({"a": 1, "b": 2, "c": 3})", limits));
}

TEST(tooManyNodesRejects) {
    JsonLimits limits;
    limits.maxNodes = 4;
    CHECK(rejects(R"({"a": [1, 2, 3]})", limits));  // root+array+3 scalars = 5
}

TEST(wideIntegerRejects) {
    CHECK(rejects(R"({"a": 1099511627776})"));  // 2^40: outside int32
    CHECK(rejects(R"({"a": -1099511627776})"));
    CHECK(!rejects(R"({"a": 2147483647})"));
    CHECK(!rejects(R"({"a": -2147483648})"));
}

TEST(floatsAndNestingAtBudgetPass) {
    CHECK(!rejects(R"({"a": 1.5, "b": {"c": []}})"));
}

TEST(hostileDiagnosticSanitizesToAscii) {
    // nlohmann quotes raw input bytes ("last read"); a hostile request
    // would smuggle invalid UTF-8 into the message, which embeds into
    // error replies that must dump as JSON. Fuzzer-found daemon crash.
    try {
        BoundedJsonParser::parse("\xff\xfe{\"a\":1}");
        CHECK(false);
    } catch (const ProtocolException& e) {
        CHECK(e.category() == ProtocolCategory::Malformed);
        for (unsigned char c : std::string(e.what())) {
            CHECK(c == '\t' || c == '\n' || (c >= 0x20 && c <= 0x7e));
        }
    }
}

TEST(syntaxErrorCarriesDiagnostic) {
    // Malformed JSON fails closed with the nlohmann diagnostic (position +
    // offending token), not a bare "rejected".
    try {
        BoundedJsonParser::parse("{not json");
        CHECK(false);
    } catch (const ProtocolException& e) {
        CHECK(e.category() == ProtocolCategory::Malformed);
        CHECK(std::string(e.what()).find("parse error") != std::string::npos);
    }
}

A2UI_TEST_MAIN()
