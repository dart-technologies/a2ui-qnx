// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Loopback tests for the Linux signal intake: post updates over UDS
// datagrams, verify acks and registry state.
#include <errno.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <future>
#include <string>
#include <thread>

#include "a2ui_test.h"
#include "bridge_util.h"
#include "signal_intake.h"
#include "signal_post.h"
#include "signal_registry.h"

using namespace a2ui;

namespace {

std::string socketPath() {
    char buf[128];
    snprintf(buf, sizeof(buf), "/tmp/a2ui-test-signals-%d.sock", static_cast<int>(getpid()));
    return std::string(buf);
}

SignalRegistry* registry() {
    static SignalRegistry registry;
    return &registry;
}

EndpointContext intakeCtx(SignalRegistry* signals) {
    EndpointContext ctx;
    ctx.signals = signals;
    return ctx;
}

void startIntake(const std::string& path) {
    static bool started = false;
    if (!started) {
        started = true;
        // std::thread does not apply default args through the function
        // pointer, so the readiness promise passes explicitly.
        std::thread(ports::runSignalIntake, intakeCtx(registry()), path,
                    std::promise<bool>()).detach();
        usleep(100000);  // let bind complete
    }
}

ResolvedSignals resolveNow(const std::string& display) {
    return registry()->resolve(display, 9000000000LL, false);
}

std::string blackholePath() {
    char buf[128];
    snprintf(buf, sizeof(buf), "/tmp/a2ui-test-blackhole-%d.sock", static_cast<int>(getpid()));
    return std::string(buf);
}

}  // namespace

TEST(validUpdateAcksAndResolves) {
    startIntake(socketPath());
    std::string ack = ports::postSignalUpdate(
        socketPath(), R"({"display":"driver","mask":0,"source":"delivered"})");
    CHECK_EQ(ack, "ok\n");
    ResolvedSignals resolved = resolveNow("driver");
    CHECK_EQ(resolved.mask, 0);
    CHECK(resolved.source == RestrictionsSource::Delivered);
}

TEST(disconnectedFailsClosed) {
    startIntake(socketPath());
    std::string ack = ports::postSignalUpdate(
        socketPath(), R"({"display":"passenger","mask":0,"source":"disconnected"})");
    CHECK_EQ(ack, "ok\n");
    // Posted mask 0 is discarded: disconnect resolves fail-closed.
    ResolvedSignals resolved = resolveNow("passenger");
    CHECK(!resolved.trustworthy);
    CHECK_EQ(resolved.mask, 0x1ff);
}

TEST(garbageLeavesRegistryUntouched) {
    startIntake(socketPath());
    CHECK_EQ(ports::postSignalUpdate(socketPath(), "not json").substr(0, 6), "error:");
    CHECK_EQ(ports::postSignalUpdate(socketPath(), R"({"display":"ghost"})").substr(0, 6), "error:");
    CHECK_EQ(ports::postSignalUpdate(socketPath(),
                              R"({"display":"ghost","mask":-1,"source":"delivered"})")
                 .substr(0, 6),
             "error:");
    ResolvedSignals resolved = resolveNow("ghost");
    CHECK(resolved.source == RestrictionsSource::NeverDelivered);
}

TEST(oversizeNeverHitsTheWire) {
    startIntake(socketPath());
    // Client-side refusal: identical on every OS (macOS datagrams cap at
    // 2048 B, so wire delivery of over-cap updates is OS-dependent).
    CHECK(ports::postSignalUpdate(socketPath(), std::string(5000, 'x')).empty());
}

TEST(handlerRefusesOversizeDirectly) {
    SignalRegistry local;
    CHECK_EQ(ports::handleSignalDatagram(intakeCtx(&local), std::string(5000, 'x')),
             "error: update exceeds 4KiB\n");
    CHECK(local.resolve("driver", 9000000000LL, false).source ==
          RestrictionsSource::NeverDelivered);
}

TEST(handlerAckShapes) {
    SignalRegistry local;
    const auto ctx = intakeCtx(&local);
    CHECK_EQ(ports::handleSignalDatagram(ctx, "not json"), "error: malformed JSON\n");
    CHECK_EQ(ports::handleSignalDatagram(ctx, R"({"display":"d"})"),
             "error: malformed update\n");
    CHECK_EQ(ports::handleSignalDatagram(
                 ctx, R"({"display":"driver","mask":0,"source":"delivered"})"),
             "ok\n");
    ResolvedSignals resolved = local.resolve("driver", 9000000000LL, false);
    CHECK_EQ(resolved.mask, 0);
    CHECK(resolved.source == RestrictionsSource::Delivered);
}

TEST(unknownSocketTimesOut) {
    CHECK(ports::postSignalUpdate("/tmp/a2ui-test-nowhere-9.sock", "{}").empty());
}

TEST(postReadingTimeoutBoundsTheWait) {
    // A listener that never acks: the 100 ms bridge bound returns promptly
    // instead of blocking for the 1 s default.
    std::string path = blackholePath();
    int fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    CHECK(fd >= 0);
    if (fd < 0) {
        return;
    }
    sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    unlink(path.c_str());
    CHECK(bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
    auto start = std::chrono::steady_clock::now();
    std::string ack = ports::postReading(path, "driver", 1, "delivered", 100);
    auto elapsed = std::chrono::steady_clock::now() - start;
    close(fd);
    unlink(path.c_str());
    CHECK(ack.empty());
    CHECK(elapsed < std::chrono::milliseconds(500));
}

#if defined(__linux__)
TEST(fullAckQueueDoesNotBlockOtherSignalProducers) {
    startIntake(socketPath());
    auto address = [](const std::string& path) {
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        memcpy(addr.sun_path, path.c_str(), path.size() + 1);
        return addr;
    };
    const auto path = blackholePath();
    const auto blocked = address(path);
    const auto intake = address(socketPath());
    const int receiver = socket(AF_UNIX, SOCK_DGRAM, 0);
    CHECK(receiver >= 0);
    unlink(path.c_str());
    CHECK_EQ(bind(receiver, reinterpret_cast<const sockaddr*>(&blocked), sizeof(blocked)), 0);
    int fillers[8];
    bool full = false;
    for (int& filler : fillers) {
        filler = socket(AF_UNIX, SOCK_DGRAM, 0);
        CHECK(filler >= 0);
        int sent = 0;
        while (!full && sent < 4096 &&
               sendto(filler, "x", 1, MSG_DONTWAIT, reinterpret_cast<const sockaddr*>(&blocked),
                      sizeof(blocked)) == 1) {
            ++sent;
        }
        // A fresh sender has no buffered bytes of its own: EAGAIN here
        // demonstrates saturation of the receiver, not a sender buffer.
        if (sent == 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            full = true;
        }
    }
    CHECK(full);
    CHECK_EQ(sendto(receiver, "{}", 2, 0, reinterpret_cast<const sockaddr*>(&intake),
                    sizeof(intake)), 2);
    const auto ack = ports::postSignalUpdate(
        socketPath(), R"({"display":"priority","mask":0,"source":"delivered"})", 500);
    for (int filler : fillers) {
        close(filler);
    }
    close(receiver);
    unlink(path.c_str());
    CHECK_EQ(ack, "ok\n");
    CHECK(resolveNow("priority").trustworthy);
}
#endif

A2UI_TEST_MAIN()
