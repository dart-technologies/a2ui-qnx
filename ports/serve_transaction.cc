// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "serve_transaction.h"

#include <signal.h>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <string>

#include "fd_stream.h"
#include "framing.h"
#include "transaction_server.h"

namespace a2ui {
namespace ports {

static_assert(kFrameCapBytes == kMaxRequestBytes, "frame cap must match the drive cap");

namespace {

constexpr int kIdleTimeoutMs = 10000;
constexpr int kMaxConnections = 32;

// Fixed buffer, filled at install time: the handler runs on a signal stack
// where touching a std::string is undefined behavior. 256 covers sun_path
// (107 max; over-long paths refuse before install).
constexpr std::size_t kUnlinkPathMax = 256;
char g_unlinkPath[kUnlinkPathMax] = {0};

std::atomic<int> g_liveConnections{0};
void (*g_oldSigint)(int) = SIG_DFL;
void (*g_oldSigterm)(int) = SIG_DFL;

void onShutdownSignal(int signum) {
    if (g_unlinkPath[0] != '\0') {
        unlink(g_unlinkPath);
    }
    signal(signum, signum == SIGINT ? g_oldSigint : g_oldSigterm);
    raise(signum);
}

}  // namespace

void installShutdownHandler(const std::string& socketPathToUnlink) {
    std::size_t len = socketPathToUnlink.size();
    if (len >= kUnlinkPathMax) {
        len = kUnlinkPathMax - 1;
    }
    memcpy(g_unlinkPath, socketPathToUnlink.data(), len);
    g_unlinkPath[len] = '\0';
    // Re-arm guard: installing twice must not chain the handler to itself
    // (re-raise would recurse forever). First install wins.
    void (*oldInt)(int) = signal(SIGINT, onShutdownSignal);
    if (oldInt != onShutdownSignal) {
        g_oldSigint = oldInt;
    }
    void (*oldTerm)(int) = signal(SIGTERM, onShutdownSignal);
    if (oldTerm != onShutdownSignal) {
        g_oldSigterm = oldTerm;
    }
}

bool tryAcquireConnection() {
    int live = g_liveConnections.load();
    while (live < kMaxConnections) {
        if (g_liveConnections.compare_exchange_weak(live, live + 1)) {
            return true;
        }
    }
    return false;
}

void releaseConnection() {
    g_liveConnections.fetch_sub(1);
}

void serveFramedConnection(int conn, const EndpointContext& ctx, AuditSink audit) {
    struct SlotGuard {
        ~SlotGuard() { releaseConnection(); }
    } slot;
    FdStream stream(conn, kIdleTimeoutMs);
    for (;;) {
        char prefix[4];
        if (!stream.readFully(prefix, sizeof(prefix))) {
            break;  // EOF, timeout, or error: peer is done.
        }
        uint32_t len = decodeLength(prefix);
        if (len > kMaxRequestBytes) {
            std::string reply = requestTooLargeError();
            if (audit) {
                audit("<oversize:" + std::to_string(len) + ">", reply);
            }
            std::string frame;
            encodeFrame(reply, frame);  // error shape always fits
            stream.writeAll(frame);
            break;  // fail-closed: no resync on a hostile length
        }
        std::string request(len, '\0');
        if (len > 0 && !stream.readFully(request.data(), len)) {
            break;  // truncated body
        }
        std::string reply = driveTransaction(request, ctx);
        // NOTE: `>` not `>=` here is deliberate (length prefix needs no
        // terminator byte, unlike the channel's NUL): a reply at exactly
        // the cap is deliverable on stream seams. See transaction_server.h.
        if (reply.size() > kMaxReplyBytes) {
            reply = replyTooLargeError();
        }
        if (audit) {
            audit(request, reply);  // what was sent, channel-seam style
        }
        std::string frame;
        if (!encodeFrame(reply, frame, kMaxReplyBytes) || !stream.writeAll(frame)) {
            break;
        }
    }
    close(conn);
}

}  // namespace ports
}  // namespace a2ui
