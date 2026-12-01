// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the length-prefix framing shared by stream transports.
#include <cstdint>
#include <string>

#include "a2ui_test.h"
#include "framing.h"
#include "transaction_server.h"

using namespace a2ui;

TEST(roundTrip) {
    std::string out;
    CHECK(ports::encodeFrame(R"({"surfaceId":"s"})", out));
    CHECK_EQ(out.size(), static_cast<std::size_t>(4 + 17));
    CHECK_EQ(ports::decodeLength(out.data()), 17u);
    CHECK_EQ(out.substr(4), R"({"surfaceId":"s"})");
}

TEST(emptyPayloadRoundTrips) {
    std::string out;
    CHECK(ports::encodeFrame("", out));
    CHECK_EQ(out.size(), static_cast<std::size_t>(4));
    CHECK_EQ(ports::decodeLength(out.data()), 0u);
}

TEST(oversizeRefusesWithoutOutput) {
    std::string big(ports::kFrameCapBytes + 1, 'x');
    std::string out = "untouched";
    CHECK(!ports::encodeFrame(big, out));
    CHECK_EQ(out, "untouched");
    std::string edge(ports::kFrameCapBytes, 'y');
    CHECK(ports::encodeFrame(edge, out));
    CHECK_EQ(out.size(), 4 + ports::kFrameCapBytes);
}

TEST(byteOrderIsBigEndian) {
    const char prefix[4] = {0x01, 0x02, 0x03, 0x04};
    CHECK_EQ(ports::decodeLength(prefix), 0x01020304u);
}

TEST(frameCapMatchesDriveCap) {
    CHECK_EQ(ports::kFrameCapBytes, kMaxRequestBytes);
}

TEST(replyCapParamFitsLargeReplies) {
    // Replies legitimately run past the 64 KiB request cap: the encoder's
    // cap parameter carries them, with the same boundary (== cap fits).
    std::string big(100 * 1024, 'x');
    std::string out;
    CHECK(!ports::encodeFrame(big, out));
    CHECK(ports::encodeFrame(big, out, kMaxReplyBytes));
    CHECK_EQ(out.size(), 4 + big.size());
    std::string edge(kMaxReplyBytes, 'y');
    CHECK(ports::encodeFrame(edge, out, kMaxReplyBytes));
    std::string over(kMaxReplyBytes + 1, 'z');
    out = "untouched";
    CHECK(!ports::encodeFrame(over, out, kMaxReplyBytes));
    CHECK_EQ(out, "untouched");
}

A2UI_TEST_MAIN()
