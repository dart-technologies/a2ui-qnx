// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_intake.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <string>
#include <vector>

#include "bounded_json.h"
#include "signal_parse.h"
#include "transaction_server.h"

namespace a2ui {
namespace ports {

namespace {

int64_t steadyNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}  // namespace

std::string handleSignalDatagram(const EndpointContext& ctx, const std::string& text) {
    if (ctx.signals == nullptr) {
        return "error: no registry\n";
    }
    if (text.size() > kMaxSignalBytes) {
        return "error: update exceeds 4KiB\n";
    }
    Json wire;
    try {
        wire = BoundedJsonParser::parse(text);
    } catch (const std::exception&) {
        return "error: malformed JSON\n";
    }
    if (wire.is_object() && wire.contains("op") && wire["op"] == "voice-invoke") {
        return trustedVoiceInvoke(wire, ctx);
    }
    std::string display;
    int mask = 0, maxString = 0, maxItems = 0, maxDepth = 0;
    int64_t staleNs = 0;
    RestrictionsSource source = RestrictionsSource::NeverDelivered;
    if (!parseSignalUpdate(wire, display, mask, source, maxString, maxItems, maxDepth,
                           staleNs)) {
        return "error: malformed update\n";
    }
    ctx.signals->update(display, mask, source, maxString, maxItems, maxDepth, steadyNs(), staleNs);
    return "ok\n";
}

int runSignalIntake(EndpointContext ctx, const std::string& socketPath,
                    std::promise<bool> ready) {
    auto setReady = [&ready](bool ok) {
        try {
            ready.set_value(ok);
        } catch (const std::future_error&) {  // NOLINT: double-set is benign
        }
    };
    if (ctx.signals == nullptr) {
        fprintf(stderr, "a2uid: signal intake needs a registry\n");
        setReady(false);
        return 1;
    }
    if (socketPath.size() + 1 > sizeof(sockaddr_un::sun_path)) {
        fprintf(stderr, "a2uid: signal socket path too long: %s\n", socketPath.c_str());
        setReady(false);
        return 1;
    }
    int fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("a2uid: signal socket");
        setReady(false);
        return 1;
    }
    unlink(socketPath.c_str());
    sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, socketPath.c_str(), socketPath.size() + 1);
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        perror("a2uid: signal bind");
        close(fd);
        setReady(false);
        return 1;
    }
    // chmod (not fchmod): macOS rejects fchmod on socket fds, Linux allows
    // it — the path form works on both.
    if (chmod(socketPath.c_str(), 0600) != 0) {
        perror("a2uid: chmod(signal)");
        close(fd);
        setReady(false);
        return 1;
    }
    printf("a2uid: signal intake at %s\n", socketPath.c_str());
    fflush(stdout);
    setReady(true);
    // Sized past the cap so an oversize datagram is observable (and refused)
    // instead of silently truncated by the receive buffer.
    std::vector<char> buf(kMaxSignalBytes + 1);
    for (;;) {
        sockaddr_un peer;
        socklen_t peerLen = sizeof(peer);
        ssize_t count =
            recvfrom(fd, buf.data(), buf.size(), 0, reinterpret_cast<sockaddr*>(&peer), &peerLen);
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("a2uid: signal recvfrom");
            close(fd);
            return 1;
        }
        std::string ack =
            handleSignalDatagram(ctx, std::string(buf.data(), static_cast<std::size_t>(count)));
        sendto(fd, ack.data(), ack.size(), MSG_DONTWAIT, reinterpret_cast<sockaddr*>(&peer),
               peerLen);
    }
    return 0;
}

}  // namespace ports
}  // namespace a2ui
