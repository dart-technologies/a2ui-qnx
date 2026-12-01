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

TEST(defaultStalenessExpires) {
    // No explicit staleness: trusted inside 30 s, fail-closed past it (a
    // dead bridge must not stay trusted forever).
    SignalRegistry registry;
    registry.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 1000);
    CHECK(registry.resolve("driver", 1000 + kDefaultMaxStalenessNs - 1, false).trustworthy);
    ResolvedSignals stale =
        registry.resolve("driver", 1000 + kDefaultMaxStalenessNs + 1, false);
    CHECK(!stale.trustworthy);
    CHECK_EQ(stale.mask, 0x1ff);
}

TEST(explicitStalenessOverridesDefault) {
    // Explicit expiry still wins over the default in both directions.
    SignalRegistry registry;
    registry.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 1000,
                    /*maxStalenessNs=*/500);
    CHECK(!registry.resolve("driver", 1600, false).trustworthy);
    registry.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 2000,
                    /*maxStalenessNs=*/kDefaultMaxStalenessNs + 1000);
    CHECK(registry.resolve("driver", 2000 + kDefaultMaxStalenessNs, false).trustworthy);
}

TEST(capacityEvictsStalestUpdate) {
    SignalRegistry registry;
    for (size_t i = 0; i <= kSignalRegistryCapacity; ++i) {
        registry.update("display" + std::to_string(i), 0x0, RestrictionsSource::Delivered, 0,
                        0, 0, static_cast<int64_t>(1000 + i));
    }
    // 65 updates into 64 slots: display0 (stalest) evicted fail-closed,
    // the newest still resolves.
    ResolvedSignals evicted = registry.resolve("display0", 2000, false);
    CHECK(!evicted.trustworthy);
    CHECK(evicted.source == RestrictionsSource::NeverDelivered);
    CHECK(registry.resolve("display" + std::to_string(kSignalRegistryCapacity), 2000, false)
              .trustworthy);
}

A2UI_TEST_MAIN()
