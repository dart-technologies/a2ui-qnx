// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the accept-loop guards: the connection-slot cap a guest
// fork-bombing connects meets. Runs in its own binary (no servers): the
// slot counter is process-global, so server-backed tests would race it.
#include <thread>
#include <vector>

#include "a2ui_test.h"
#include "serve_transaction.h"

using namespace a2ui;

namespace {

// kMaxConnections is private to serve_transaction.cc; the contract is the
// observable behavior (32 acquires, 33rd refuses). If the cap moves, this
// number moves with it — deliberately, in the open.
constexpr int kExpectedSlots = 32;

}  // namespace

TEST(slotsCapAndRecycle) {
    for (int i = 0; i < kExpectedSlots; ++i) {
        CHECK(ports::tryAcquireConnection());
    }
    CHECK(!ports::tryAcquireConnection());
    ports::releaseConnection();
    CHECK(ports::tryAcquireConnection());
    for (int i = 0; i < kExpectedSlots; ++i) {
        ports::releaseConnection();
    }
    // Fully recycled: the whole cap acquires again.
    for (int i = 0; i < kExpectedSlots; ++i) {
        CHECK(ports::tryAcquireConnection());
    }
    for (int i = 0; i < kExpectedSlots; ++i) {
        ports::releaseConnection();
    }
}

TEST(concurrentAcquireReleaseSettles) {
    // Lock-free CAS under contention: no crash, no lost slot (the full cap
    // acquires again afterwards).
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([]() {
            for (int i = 0; i < 1000; ++i) {
                if (ports::tryAcquireConnection()) {
                    ports::releaseConnection();
                }
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    for (int i = 0; i < kExpectedSlots; ++i) {
        CHECK(ports::tryAcquireConnection());
    }
    for (int i = 0; i < kExpectedSlots; ++i) {
        ports::releaseConnection();
    }
}

A2UI_TEST_MAIN()
