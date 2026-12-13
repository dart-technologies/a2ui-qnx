// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Loopback tests for the Linux UDS drive server: verdicts over the socket
// must equal driveTransaction() called directly (backend parity lock), plus
// the fault shapes a hostile guest can send.
#include <stdio.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <future>
#include <string>
#include <thread>
#include <vector>

#include "a2ui_test.h"
#include "endpoint.h"
#include "fd_stream.h"
#include "framing.h"
#include "serve_transaction.h"
#include "signal_intake.h"
#include "signal_post.h"
#include "transaction_server.h"
#include "uds_server.h"

using namespace a2ui;

namespace {

std::string driveSock() {
    char buf[128];
    snprintf(buf, sizeof(buf), "/tmp/a2ui-test-drive-%d.sock", static_cast<int>(getpid()));
    return std::string(buf);
}

std::string signalSock() {
    char buf[128];
    snprintf(buf, sizeof(buf), "/tmp/a2ui-test-drvsig-%d.sock", static_cast<int>(getpid()));
    return std::string(buf);
}

SignalRegistry* registry() {
    static SignalRegistry registry;
    return &registry;
}

EndpointContext serverCtx() {
    EndpointContext ctx;
    ctx.signals = registry();
    return ctx;
}

void startServers() {
    static bool started = false;
    if (!started) {
        started = true;
        // std::thread does not apply default args through the function
        // pointer, so the readiness promises pass explicitly.
        std::thread(ports::runSignalIntake, serverCtx(), signalSock(), std::promise<bool>())
            .detach();
        std::thread(ports::runUdsServer, serverCtx(), driveSock(), ports::AuditSink(),
                    std::promise<bool>(), ports::ConnectionLimits{32, 8, 2000},
                    ports::UdsAccess{})
            .detach();
        usleep(200000);  // let both binds complete
    }
}

int connectDrive() {
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return -1;
    }
    sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    std::string path = driveSock();
    memcpy(addr.sun_path, path.c_str(), path.size() + 1);
    for (int attempt = 0; attempt < 20; ++attempt) {
        if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
            return fd;
        }
        usleep(50000);
    }
    close(fd);
    return -1;
}

// One framed transaction on an open connection. Empty on any failure.
std::string transact(ports::FdStream& stream, const std::string& request) {
    std::string frame;
    if (!ports::encodeFrame(request, frame) || !stream.writeAll(frame)) {
        return {};
    }
    char prefix[4];
    if (!stream.readFully(prefix, sizeof(prefix))) {
        return {};
    }
    uint32_t len = ports::decodeLength(prefix);
    std::string reply(len, '\0');
    if (len > 0 && !stream.readFully(reply.data(), len)) {
        return {};
    }
    return reply;
}

std::string driveVector() {
    return R"({"surfaceId":"s","version":"1.0","catalogId":"automotive",)"
           R"("components":[{"id":"store","component":"Button","action":"purchase"},)"
           R"({"id":"root","component":"Column","children":["store"]}],)"
           R"("root":"root","display":"driver"})";
}

}  // namespace

TEST(concurrentClientsAllGetCorrectVerdicts) {
    // ThreadSanitizer bait: 8 clients x 25 transactions on separate
    // connections hammer the registry and slot mutexes together.
    startServers();
    CHECK_EQ(ports::postSignalUpdate(signalSock(),
                              R"({"display":"driver","mask":0,"source":"delivered"})"),
             "ok\n");
    std::atomic<int> confirms{0};
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&]() {
            int fd = connectDrive();
            if (fd < 0) {
                ++failures;
                return;
            }
            ports::FdStream stream(fd);
            for (int i = 0; i < 25; ++i) {
                std::string reply = transact(stream, driveVector());
                if (reply.empty()) {
                    ++failures;
                    break;
                }
                if (Json::parse(reply)["decisions"]["store"].get<std::string>() ==
                    "CONFIRM") {
                    ++confirms;
                } else {
                    ++failures;
                }
            }
            close(fd);
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    CHECK_EQ(failures.load(), 0);
    CHECK_EQ(confirms.load(), 8 * 25);
}

TEST(framedLoopOverSocketpairMatchesDirectCall) {
    // VIRTIO-DESIGN validation step 1: the framed codec + serve loop run
    // over any byte stream (socketpair here, virtio-serial on target).
    int pair[2] = {-1, -1};
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    CHECK(ports::tryAcquireConnection());  // serve loop releases on exit
    std::thread server([fd = pair[0]]() {
        ports::serveFramedConnection(fd, serverCtx(), ports::AuditSink());
    });
    ports::FdStream stream(pair[1]);
    std::string reply = transact(stream, driveVector());
    CHECK(!reply.empty());
    CHECK_EQ(reply, driveTransaction(driveVector(), serverCtx()));
    close(pair[1]);  // EOF ends the serve loop; the thread then exits.
    server.join();
}

TEST(socketRepliesEqualDirectCall) {
    startServers();
    int fd = connectDrive();
    CHECK(fd >= 0);
    ports::FdStream stream(fd);
    std::string reply = transact(stream, driveVector());
    CHECK(!reply.empty());
    CHECK_EQ(reply, driveTransaction(driveVector(), serverCtx()));
    // Second transaction on the same connection works.
    std::string again = transact(stream, driveVector());
    CHECK_EQ(again, reply);
    close(fd);
}

TEST(oversizeLengthFailsClosed) {
    startServers();
    int fd = connectDrive();
    CHECK(fd >= 0);
    ports::FdStream stream(fd);
    // Hostile length prefix: 1 MiB announced, nothing follows.
    char prefix[4] = {0x00, 0x10, 0x00, 0x00};
    CHECK(stream.writeAll(prefix, sizeof(prefix)));
    char replyPrefix[4] = {0, 0, 0, 0};
    if (!stream.readFully(replyPrefix, sizeof(replyPrefix))) {
        CHECK(false);  // connection died; nothing further to assert here
        close(fd);
        return;
    }
    uint32_t len = ports::decodeLength(replyPrefix);
    std::string reply(len, '\0');
    CHECK(stream.readFully(reply.data(), len));
    CHECK_EQ(reply, requestTooLargeError());
    // Connection is closed after the refusal: no further transactions.
    CHECK(!stream.readFully(replyPrefix, sizeof(replyPrefix)));
    close(fd);
}

TEST(guestSnapshotRejects) {
    startServers();
    int fd = connectDrive();
    CHECK(fd >= 0);
    ports::FdStream stream(fd);
    std::string withSnapshot = driveVector();
    withSnapshot.back() = ',';  // inject a snapshot into a valid vector
    withSnapshot += R"("snapshot":{"mask":0,"trustworthy":true}})";
    std::string reply = transact(stream, withSnapshot);
    CHECK(reply.find("client snapshots disabled") != std::string::npos);
    CHECK(reply.find("\"error\"") != std::string::npos);
    close(fd);
}

TEST(garbageJsonIsMalformed) {
    startServers();
    int fd = connectDrive();
    CHECK(fd >= 0);
    ports::FdStream stream(fd);
    std::string reply = transact(stream, "{{{");
    CHECK(reply.find("\"error\"") != std::string::npos);
    CHECK(reply.find("malformed") != std::string::npos);
    close(fd);
}

TEST(signalPostChangesDriveVerdicts) {
    startServers();
    CHECK_EQ(ports::postSignalUpdate(
                 signalSock(), R"({"display":"driver","mask":0,"source":"delivered"})"),
             "ok\n");
    int fd = connectDrive();
    CHECK(fd >= 0);
    ports::FdStream stream(fd);
    std::string reply = transact(stream, driveVector());
    CHECK(reply.find("\"mask\":0") != std::string::npos);
    CHECK(reply.find("\"source\":\"delivered\"") != std::string::npos);
    // Parity still holds with a live reading.
    CHECK_EQ(reply, driveTransaction(driveVector(), serverCtx()));
    close(fd);
}

A2UI_TEST_MAIN()
