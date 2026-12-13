// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "serve_transaction.h"

#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <cstring>
#include <map>
#include <mutex>
#include <string>

#include "fd_stream.h"
#include "framing.h"
#include "transaction_server.h"

namespace a2ui {
namespace ports {

static_assert(kFrameCapBytes == kMaxRequestBytes, "frame cap must match the drive cap");

namespace {

constexpr int kIdleTimeoutMs = 10000;

// Fixed buffer, filled at install time: the handler runs on a signal stack
// where touching a std::string is undefined behavior. 256 covers sun_path
// (107 max; over-long paths refuse before install).
constexpr std::size_t kUnlinkPathMax = 256;
char g_unlinkPath[kUnlinkPathMax] = {0};

struct ConnectionState {
    std::mutex mutex;
    std::map<Peer, int> peers;
    int live = 0;
};

ConnectionState& connectionState() {
    // Detached connection threads may still release slots at process exit.
    static auto* const state = new ConnectionState;
    return *state;
}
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

bool tryAcquireConnection(Peer peer, ConnectionLimits limits) {
    auto& state = connectionState();
    std::lock_guard<std::mutex> lock(state.mutex);
    if (state.live >= limits.total) {
        return false;
    }
    const auto priority = state.peers.find(kPriorityPeer);
    const int priorityLive = priority == state.peers.end() ? 0 : priority->second;
    if (limits.reservePriority && peer != kPriorityPeer &&
        state.live - priorityLive >= limits.total - limits.total / 4) {
        return false;
    }
    const int limit = peer == kDemoTcpPeer ? limits.total / 4
                      : peer >= 0         ? limits.perUid
                                          : limits.total;
    if (limit < 1) {
        return false;
    }
    int& active = state.peers[peer];
    if (active >= limit) {
        return false;
    }
    ++active;
    ++state.live;
    return true;
}

void releaseConnection(Peer peer) {
    auto& state = connectionState();
    std::lock_guard<std::mutex> lock(state.mutex);
    auto entry = state.peers.find(peer);
    if (--entry->second == 0) {
        state.peers.erase(entry);
    }
    --state.live;
}

void serveFramedConnection(int conn, const EndpointContext& ctx, AuditSink audit, Peer peer,
                           int timeoutMs) {
    struct SlotGuard {
        int conn;
        Peer peer;
        ~SlotGuard() {
            close(conn);
            releaseConnection(peer);
        }
    } slot{conn, peer};
    const int flags = fcntl(conn, F_GETFL);
    if (flags == -1 || fcntl(conn, F_SETFL, flags | O_NONBLOCK) == -1) {  // NOLINT(bugprone-signed-bitwise)
        return;
    }
    FdStream stream(conn, timeoutMs);
    FdStream idle(conn, kIdleTimeoutMs);
    for (;;) {
        char prefix[4];
        if (!idle.readFully(prefix, 1) ||
            !stream.readFully(prefix + 1, sizeof(prefix) - 1)) {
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
}

}  // namespace ports
}  // namespace a2ui
