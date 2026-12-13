// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the accept-loop guards: the connection-slot cap a guest
// fork-bombing connects meets. Runs in its own binary (no servers): the
// slot counter is process-global, so server-backed tests would race it.
#include <chrono>
#include <thread>
#include <unistd.h>
#include <vector>

#include "a2ui_test.h"
#include "fd_stream.h"
#include "serve_transaction.h"
#include "transaction_server.h"

using namespace a2ui;

namespace {

// kMaxConnections is private to serve_transaction.cc; the contract is the
// observable behavior (32 acquires, 33rd refuses). If the cap moves, this
// number moves with it — deliberately, in the open.
constexpr int kExpectedSlots = 32;

}  // namespace

TEST(peerQuotaAndDemoIsolation) {
    const ports::ConnectionLimits limits{8, 2, 2000};
    CHECK(ports::tryAcquireConnection(1, limits));
    CHECK(ports::tryAcquireConnection(1, limits));
    CHECK(!ports::tryAcquireConnection(1, limits));
    CHECK(ports::tryAcquireConnection(2, limits));
    CHECK(ports::tryAcquireConnection(ports::kDemoTcpPeer, limits));
    CHECK(ports::tryAcquireConnection(ports::kDemoTcpPeer, limits));
    CHECK(!ports::tryAcquireConnection(ports::kDemoTcpPeer, limits));
    ports::releaseConnection(1);
    CHECK(ports::tryAcquireConnection(1, limits));
    ports::releaseConnection(1);
    ports::releaseConnection(1);
    ports::releaseConnection(2);
    ports::releaseConnection(ports::kDemoTcpPeer);
    ports::releaseConnection(ports::kDemoTcpPeer);
}

TEST(pendingTransactionSaturationRetainsExistingState) {
    TransactionSlots<int, std::string> slots(2);
    *slots.acquire(1) = "original";
    CHECK(slots.acquire(2) != nullptr);
    CHECK(slots.acquire(3) == nullptr);
    CHECK_EQ(*slots.acquire(1), "original");
    slots.erase(1);
    CHECK(slots.acquire(3)->empty());
    CHECK(slots.acquire(1) == nullptr);
}

TEST(guestUidsCannotConsumePriorityReserve) {
    const ports::ConnectionLimits limits{8, 2, 2000, true};
    for (ports::Peer uid = 0; uid < 3; ++uid) {
        CHECK(ports::tryAcquireConnection(uid, limits));
        CHECK(ports::tryAcquireConnection(uid, limits));
        CHECK(!ports::tryAcquireConnection(uid, limits));
    }
    CHECK(!ports::tryAcquireConnection(3, limits));
    CHECK(ports::tryAcquireConnection(ports::kPriorityPeer, limits));
    CHECK(ports::tryAcquireConnection(ports::kPriorityPeer, limits));
    CHECK(!ports::tryAcquireConnection(ports::kPriorityPeer, limits));
    for (ports::Peer uid = 0; uid < 3; ++uid) {
        ports::releaseConnection(uid);
        ports::releaseConnection(uid);
    }
    ports::releaseConnection(ports::kPriorityPeer);
    ports::releaseConnection(ports::kPriorityPeer);
}

TEST(pendingTransactionQuotaTracksPrincipalAcrossOcbs) {
    TransactionSlots<int, std::string> slots(3, 1);
    *slots.acquire(1, 10) = "held";
    CHECK(slots.acquire(2, 10) == nullptr);
    CHECK(slots.acquire(1, 11) == nullptr);
    CHECK(slots.acquire(2, 11) != nullptr);
    CHECK_EQ(*slots.acquire(1, 10), "held");
    slots.erase(1);
    CHECK(slots.acquire(3, 10) != nullptr);
}

TEST(trickledBytesDoNotResetReadDeadline) {
    int descriptors[2];
    CHECK_EQ(pipe(descriptors), 0);
    CHECK_EQ(write(descriptors[1], "x", 1), 1);
    std::thread trickle([&] {
        for (int i = 0; i < 9; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            if (write(descriptors[1], "x", 1) != 1) {
                break;
            }
        }
    });
    char bytes[10];
    ports::FdStream stream(descriptors[0], 200);
    const bool complete = stream.readFully(bytes, sizeof(bytes));
    trickle.join();
    close(descriptors[0]);
    close(descriptors[1]);
    CHECK(!complete);
}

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
