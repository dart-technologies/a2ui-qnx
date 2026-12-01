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
    ProjectionToken token = registry.issue(kForged);
    CHECK_EQ(token.id, 1ULL);
    CHECK_EQ(token.tag, 0x61be502410c2fdd2ULL);
    CHECK(registry.admit(token, kForged) == ProjectionRegistry::Admit::Allow);
}

TEST(forgedBytesWithoutTokenAreUnsigned) {
    ProjectionRegistry registry(kDemoSalt);
    registry.issue("route card");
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
    ProjectionToken token = registry.issue("route card");
    std::string tampered = "route card!";
    CHECK(registry.admit(token, tampered) == ProjectionRegistry::Admit::Tampered);
    // Cross-token replay: token A's id with token B's bytes.
    ProjectionToken other = registry.issue("purchase card");
    CHECK(registry.admit(token, "purchase card") == ProjectionRegistry::Admit::Tampered);
    CHECK(registry.admit(other, "route card") == ProjectionRegistry::Admit::Tampered);
}

TEST(evictionFailsClosed) {
    ProjectionRegistry registry(kDemoSalt, 4);
    ProjectionToken first = registry.issue("one");
    registry.issue("two");
    registry.issue("three");
    registry.issue("four");
    registry.issue("five");  // Evicts "one".
    CHECK(registry.admit(first, "one") == ProjectionRegistry::Admit::Unsigned);
    ProjectionToken fresh = registry.issue("six");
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
                ProjectionToken token = registry.issue(bytes);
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

TEST(reasonStringsMatchDemo) {
    using Admit = ProjectionRegistry::Admit;
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Allow)), "allow");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Unsigned)), "unsigned-projection");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Tampered)), "projection-tampered");
}

A2UI_TEST_MAIN()
