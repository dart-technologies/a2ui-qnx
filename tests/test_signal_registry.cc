// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the trusted signal registry: resolution, expiry,
// demo gating, and fail-closed defaults.
#include "a2ui_test.h"
#include "signal_registry.h"

using namespace a2ui;

TEST(deliveredReadingResolves) {
    SignalRegistry registry;
    registry.update("driver", 0x0, RestrictionsSource::Delivered, 60, 6, 2, 1000);
    ResolvedSignals resolved = registry.resolve("driver", 2000, false);
    CHECK_EQ(resolved.mask, 0x0);
    CHECK(resolved.trustworthy);
    CHECK_EQ(resolved.maxString, 60);
    CHECK(resolved.source == RestrictionsSource::Delivered);
}

TEST(unknownDisplayFailsClosed) {
    SignalRegistry registry;
    ResolvedSignals resolved = registry.resolve("ghost", 2000, false);
    CHECK_EQ(resolved.mask, 0x1ff);
    CHECK(!resolved.trustworthy);
    CHECK(resolved.source == RestrictionsSource::NeverDelivered);
}

TEST(expiredReadingFailsClosed) {
    SignalRegistry registry;
    registry.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 1000,
                    /*maxStalenessNs=*/500);
    CHECK(registry.resolve("driver", 1200, false).trustworthy);
    ResolvedSignals stale = registry.resolve("driver", 1600, false);
    CHECK(!stale.trustworthy);
    CHECK_EQ(stale.mask, 0x1ff);
}

TEST(disconnectedFailsClosed) {
    SignalRegistry registry;
    registry.update("driver", 0x0, RestrictionsSource::Disconnected, 0, 0, 0, 1000);
    ResolvedSignals resolved = registry.resolve("driver", 2000, false);
    CHECK(!resolved.trustworthy);
    CHECK_EQ(resolved.mask, 0x1ff);
}

TEST(demoGatedByFlag) {
    SignalRegistry registry;
    registry.update("driver", 0x0, RestrictionsSource::Demo, 0, 0, 0, 1000);
    CHECK(!registry.resolve("driver", 2000, false).trustworthy);
    ResolvedSignals demo = registry.resolve("driver", 2000, true);
    CHECK(demo.trustworthy);
    CHECK(demo.source == RestrictionsSource::Demo);
}

TEST(latestUpdateWins) {
    SignalRegistry registry;
    registry.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 1000);
    registry.update("driver", 0x1ff, RestrictionsSource::Delivered, 0, 0, 0, 2000);
    CHECK_EQ(registry.resolve("driver", 3000, false).mask, 0x1ff);
}

A2UI_TEST_MAIN()
