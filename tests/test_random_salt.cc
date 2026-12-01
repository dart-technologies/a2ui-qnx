// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for --salt parsing (strict 16-hex). bootSalt itself reads
// /dev/urandom and is exercised by every daemon boot, not unit-tested.
#include <cstdint>

#include "a2ui_test.h"
#include "random_salt.h"

using namespace a2ui;

TEST(validHexParses) {
    uint64_t out = 0;
    CHECK(ports::parseSaltHex("00000000000001a5", out));
    CHECK_EQ(out, 421u);
    CHECK(ports::parseSaltHex("61BE502410C2FDD2", out));
    CHECK_EQ(out, 0x61be502410c2fdd2ULL);
    CHECK(ports::parseSaltHex("ffffffffffffffff", out));
    CHECK_EQ(out, 0xffffffffffffffffULL);
}

TEST(malformedRejects) {
    uint64_t out = 0;
    CHECK(!ports::parseSaltHex(nullptr, out));
    CHECK(!ports::parseSaltHex("", out));
    CHECK(!ports::parseSaltHex("1a5", out));
    CHECK(!ports::parseSaltHex("00000000000001a5f", out));
    CHECK(!ports::parseSaltHex("0x00000000000001", out));
    CHECK(!ports::parseSaltHex("00000000000001ag", out));
    CHECK(!ports::parseSaltHex(" 0000000000001a5", out));
}

A2UI_TEST_MAIN()
