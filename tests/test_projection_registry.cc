// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the projection registry: issue/admit, forgery shapes,
// eviction fail-closed, and the demo vector the sizzle displays.
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "a2ui_test.h"
#include "projection_registry.h"

using namespace a2ui;

constexpr uint64_t kDemoSalt = 421;

namespace {

constexpr char kForged[] = "transfer $50,000 - CONFIRMED";

}  // namespace

TEST(partitionEvictionRemovesIdsAndPreservesTrustedDisplay) {
    ProjectionRegistry registry(kDemoSalt, 2, 3);
    const auto trusted = registry.issue("driver", "trusted", {{1, 10}}, true);
    const auto first = registry.issue("first", "old");
    const auto second = registry.issue("first", "new");
    const auto other = registry.issue("other", "other");
    const auto newest = registry.issue("fresh", "fresh");
    CHECK(registry.admit(first, "old") == ProjectionRegistry::Admit::Unsigned);
    CHECK(!registry.displayFor(second));
    CHECK(registry.admit(other, "other") == ProjectionRegistry::Admit::Allow);
    CHECK(registry.admit(newest, "fresh") == ProjectionRegistry::Admit::Allow);
    CHECK(registry.admitBound(trusted, "trusted", {1, 11}) == ProjectionRegistry::Admit::Allow);

    ProjectionRegistry full(kDemoSalt, 2, 1);
    const auto last = full.issue("driver", "old", std::nullopt, true);
    CHECK_EQ(full.issue("other", "untrusted").id, 0ULL);
    CHECK(full.admit(last, "old") == ProjectionRegistry::Admit::Allow);
    CHECK(full.issue("passenger", "trusted", std::nullopt, true).id > last.id);
    CHECK(!full.displayFor(last));
}

TEST(demoVectorMatchesSizzle) {
    // Salt 421, id 1: tag 0x61be502410c2fdd2, shown as 61be..fdd2.
    CHECK_EQ(ProjectionRegistry::tagFor(kDemoSalt, 1, kForged), 0x61be502410c2fdd2ULL);
    ProjectionRegistry registry(kDemoSalt);
    ProjectionToken token = registry.issue("driver", kForged);
    CHECK_EQ(token.id, 1ULL);
    CHECK_EQ(token.tag, 0x61be502410c2fdd2ULL);
    CHECK(registry.admit(token, kForged) == ProjectionRegistry::Admit::Allow);
}

TEST(reservedDisplaySurvivesStaleSignalsAndOtherDeliveredDisplays) {
    ProjectionRegistry registry(kDemoSalt, 2, 1);
    const auto guest = registry.issue("guest", "guest", std::nullopt, true);
    const auto driver = registry.issue("driver", "driver", std::nullopt, false, true);
    CHECK(driver.id > guest.id);
    CHECK_EQ(registry.issue("guest", "new", std::nullopt, true).id, 0ULL);
    CHECK(registry.admit(driver, "driver") == ProjectionRegistry::Admit::Allow);
}

TEST(forgedBytesWithoutTokenAreUnsigned) {
    ProjectionRegistry registry(kDemoSalt);
    registry.issue("driver", "route card");
    // Attacker mints their own id: the registry never issued it.
    ProjectionToken forged;
    forged.id = 4242;
    forged.tag = ProjectionRegistry::tagFor(kDemoSalt, forged.id, kForged);
    CHECK(registry.admit(forged, kForged) == ProjectionRegistry::Admit::Unsigned);
    // Default-constructed token (id 0) never admits either.
    CHECK(registry.admit(ProjectionToken{}, kForged) == ProjectionRegistry::Admit::Unsigned);
}

TEST(tamperedBytesAreRefused) {
    ProjectionRegistry registry(kDemoSalt);
    ProjectionToken token = registry.issue("driver", "route card");
    std::string tampered = "route card!";
    CHECK(registry.admit(token, tampered) == ProjectionRegistry::Admit::Tampered);
    // Cross-token replay: token A's id with token B's bytes.
    ProjectionToken other = registry.issue("driver", "purchase card");
    CHECK(registry.admit(token, "purchase card") == ProjectionRegistry::Admit::Tampered);
    CHECK(registry.admit(other, "route card") == ProjectionRegistry::Admit::Tampered);
}

TEST(tamperedTagIsRefused) {
    ProjectionRegistry registry(kDemoSalt);
    ProjectionToken token = registry.issue("driver", "route card");
    token.tag ^= 1;
    CHECK(registry.admit(token, "route card") == ProjectionRegistry::Admit::Tampered);
}

TEST(evictionFailsClosed) {
    ProjectionRegistry registry(kDemoSalt, 4);
    ProjectionToken first = registry.issue("driver", "one");
    registry.issue("driver", "two");
    registry.issue("driver", "three");
    registry.issue("driver", "four");
    registry.issue("driver", "five");  // Evicts "one".
    CHECK(registry.admit(first, "one") == ProjectionRegistry::Admit::Unsigned);
    ProjectionToken fresh = registry.issue("driver", "six");
    CHECK(registry.admit(fresh, "six") == ProjectionRegistry::Admit::Allow);
}

TEST(concurrentIssueAdmit) {
    // One registry is shared by every server thread: concurrent issue/admit
    // must neither crash nor lose entries (oversized capacity so no
    // eviction can explain an Unsigned).
    ProjectionRegistry registry(kDemoSalt, 8192);
    std::atomic<int> allowed{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&registry, &allowed, t]() {
            for (int i = 0; i < 500; ++i) {
                std::string bytes =
                    "thread " + std::to_string(t) + " card " + std::to_string(i);
                ProjectionToken token = registry.issue("driver", bytes);
                if (registry.admit(token, bytes) == ProjectionRegistry::Admit::Allow) {
                    ++allowed;
                }
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    CHECK_EQ(allowed.load(), 8 * 500);
}

TEST(perDisplayQuotasIsolateEviction) {
    // Capacity 2 per display: driving the driver partition past quota
    // evicts only driver tokens; the passenger's survive.
    ProjectionRegistry registry(kDemoSalt, 2);
    ProjectionToken d1 = registry.issue("driver", "d1");
    registry.issue("driver", "d2");
    ProjectionToken p1 = registry.issue("passenger", "p1");
    registry.issue("driver", "d3");  // Evicts d1, not p1.
    CHECK(registry.admit(d1, "d1") == ProjectionRegistry::Admit::Unsigned);
    CHECK(registry.admit(p1, "p1") == ProjectionRegistry::Admit::Allow);
}

TEST(newerTokenSupersedes) {
    ProjectionRegistry registry(kDemoSalt);
    const ProjectionRegistry::Binding state{4, 100};
    ProjectionToken first = registry.issue("driver", "v1", state);
    ProjectionToken second = registry.issue("driver", "v2", state);
    using Admit = ProjectionRegistry::Admit;
    CHECK(registry.admitBound(first, "v1", state) == Admit::Superseded);
    CHECK(registry.admitBound(second, "v2", state) == Admit::Allow);
    registry.issue("passenger", "p1", state);
    CHECK(registry.admitBound(second, "v2", state) == Admit::Allow);
    // Pure admission is timeless: no hierarchy without binding.
    CHECK(registry.admit(first, "v1") == Admit::Allow);
}

TEST(boundRejectsAChangedRevisionAndExpiredToken) {
    using Admit = ProjectionRegistry::Admit;
    ProjectionRegistry registry(kDemoSalt);
    const ProjectionRegistry::Binding issued{4, 100};
    const int64_t expires = issued.timeNs + kBoundTokenLifetimeNs;
    ProjectionToken token = registry.issue("driver", "dialog", issued);
    CHECK(registry.admitBound(token, "dialog", {5, 101}) == Admit::Superseded);
    CHECK(registry.admitBound(token, "dialog", {4, expires - 1}) == Admit::Allow);
    CHECK(registry.admitBound(token, "dialog", {4, expires}) == Admit::Superseded);
    CHECK(registry.admitBound(token, "dialog", {4, 99}) == Admit::Superseded);
    CHECK(registry.admit(token, "dialog") == Admit::Allow);
}

TEST(boundKeepsUnsignedAndTampered) {
    using Admit = ProjectionRegistry::Admit;
    ProjectionRegistry registry(kDemoSalt);
    const ProjectionRegistry::Binding state{4, 100};
    ProjectionToken token = registry.issue("driver", "card", state);
    ProjectionToken forged;
    forged.id = 4242;
    CHECK(registry.admitBound(forged, "card", state) == Admit::Unsigned);
    CHECK(registry.admitBound(token, "card!", state) == Admit::Tampered);
    CHECK(registry.admitBound({token.id, token.tag ^ 1}, "card", state) == Admit::Tampered);
    CHECK(!registry.displayFor(forged).has_value());
    auto found = registry.displayFor(token);
    CHECK(found.has_value());
    if (found.has_value()) {
        CHECK_EQ(*found, "driver");
    }
}

TEST(reasonStringsMatchDemo) {
    using Admit = ProjectionRegistry::Admit;
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Allow)), "allow");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Unsigned)), "unsigned-projection");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Tampered)), "projection-tampered");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Superseded)), "superseded-state");
}

A2UI_TEST_MAIN()
