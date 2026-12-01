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

namespace {

constexpr char kForged[] = "transfer $50,000 - CONFIRMED";

}  // namespace

TEST(demoVectorMatchesSizzle) {
    // Salt 421, id 1: tag 0x61be502410c2fdd2, shown as 61be..fdd2.
    CHECK_EQ(ProjectionRegistry::tagFor(kDemoSalt, 1, kForged), 0x61be502410c2fdd2ULL);
    ProjectionRegistry registry(kDemoSalt);
    ProjectionToken token = registry.issue("driver", kForged, 0, true);
    CHECK_EQ(token.id, 1ULL);
    CHECK_EQ(token.tag, 0x61be502410c2fdd2ULL);
    CHECK(registry.admit(token, kForged) == ProjectionRegistry::Admit::Allow);
}

TEST(forgedBytesWithoutTokenAreUnsigned) {
    ProjectionRegistry registry(kDemoSalt);
    registry.issue("driver", "route card", 0, true);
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
    ProjectionToken token = registry.issue("driver", "route card", 0, true);
    std::string tampered = "route card!";
    CHECK(registry.admit(token, tampered) == ProjectionRegistry::Admit::Tampered);
    // Cross-token replay: token A's id with token B's bytes.
    ProjectionToken other = registry.issue("driver", "purchase card", 0, true);
    CHECK(registry.admit(token, "purchase card") == ProjectionRegistry::Admit::Tampered);
    CHECK(registry.admit(other, "route card") == ProjectionRegistry::Admit::Tampered);
}

TEST(evictionFailsClosed) {
    ProjectionRegistry registry(kDemoSalt, 4);
    ProjectionToken first = registry.issue("driver", "one", 0, true);
    registry.issue("driver", "two", 0, true);
    registry.issue("driver", "three", 0, true);
    registry.issue("driver", "four", 0, true);
    registry.issue("driver", "five", 0, true);  // Evicts "one".
    CHECK(registry.admit(first, "one") == ProjectionRegistry::Admit::Unsigned);
    ProjectionToken fresh = registry.issue("driver", "six", 0, true);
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
                ProjectionToken token = registry.issue("driver", bytes, 0, true);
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
    ProjectionToken d1 = registry.issue("driver", "d1", 0, true);
    registry.issue("driver", "d2", 0, true);
    ProjectionToken p1 = registry.issue("passenger", "p1", 0, true);
    registry.issue("driver", "d3", 0, true);  // Evicts d1, not p1.
    CHECK(registry.admit(d1, "d1") == ProjectionRegistry::Admit::Unsigned);
    CHECK(registry.admit(p1, "p1") == ProjectionRegistry::Admit::Allow);
}

TEST(newerTokenSupersedes) {
    ProjectionRegistry registry(kDemoSalt);
    ProjectionToken first = registry.issue("driver", "v1", 0, true);
    ProjectionToken second = registry.issue("driver", "v2", 0, true);
    using Admit = ProjectionRegistry::Admit;
    CHECK(registry.admitBound(first, "v1", 0, true) == Admit::Superseded);
    CHECK(registry.admitBound(second, "v2", 0, true) == Admit::Allow);
    // Pure admission is timeless: no hierarchy without binding.
    CHECK(registry.admit(first, "v1") == Admit::Allow);
}

TEST(stricterStateSupersedesLaxerAllows) {
    using Admit = ProjectionRegistry::Admit;
    ProjectionRegistry registry(kDemoSalt);
    ProjectionToken parked = registry.issue("driver", "dialog", 0, true);
    // Parked dialog replayed at speed: refused.
    CHECK(registry.admitBound(parked, "dialog", 0x1ff, true) == Admit::Superseded);
    CHECK(registry.admitBound(parked, "dialog", 0, true) == Admit::Allow);
    // Lateral restriction change (neither subset): refused.
    ProjectionToken bit0 = registry.issue("driver", "b0", 0x001, true);
    CHECK(registry.admitBound(bit0, "b0", 0x002, true) == Admit::Superseded);
    // Pruned projection shown parked: allowed (safe direction).
    ProjectionToken strict = registry.issue("driver", "pruned", 0x1ff, true);
    CHECK(registry.admitBound(strict, "pruned", 0, true) == Admit::Allow);
    // Trust dropped since issuance: untrusted counts as fully restricted.
    // Fresh registry so the newer-token rule cannot mask the trust rule.
    ProjectionRegistry registry2(kDemoSalt);
    ProjectionToken trusted = registry2.issue("driver", "t", 0, true);
    CHECK(registry2.admitBound(trusted, "t", 0, false) == Admit::Superseded);
    CHECK(registry2.admitBound(trusted, "t", 0, true) == Admit::Allow);
}

TEST(boundKeepsUnsignedAndTampered) {
    using Admit = ProjectionRegistry::Admit;
    ProjectionRegistry registry(kDemoSalt);
    ProjectionToken token = registry.issue("driver", "card", 0, true);
    ProjectionToken forged;
    forged.id = 4242;
    CHECK(registry.admitBound(forged, "card", 0, true) == Admit::Unsigned);
    CHECK(registry.admitBound(token, "card!", 0, true) == Admit::Tampered);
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
