// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_post.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "transaction_server.h"

namespace a2ui {
namespace ports {

std::string postSignalUpdate(const std::string& socketPath, const std::string& updateJson,
                             int timeoutMs) {
    if (socketPath.size() + 1 > sizeof(sockaddr_un::sun_path)) {
        return {};
    }
    // Client-side cap: datagram MTUs are OS-limited (2048 B on macOS), so an
    // over-cap update refuses here, identically on every platform. The intake
    // enforces the same cap for senders that bypass this helper.
    if (updateJson.size() > kMaxSignalBytes) {
        return {};
    }
    int fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) {
        return {};
    }
    // AF_UNIX datagram clients must bind a pathname to receive the ack. A
    // fresh mkdtemp 0700 directory per call (not a predictable pid-seq path
    // + unlink): no symlink race, no shared counter, nothing to guess.
    char dirTemplate[] = "/tmp/a2ui-post-XXXXXX";
    if (mkdtemp(dirTemplate) == nullptr) {
        close(fd);
        return {};
    }
    std::string ownPath = std::string(dirTemplate) + "/sock";
    auto cleanupDir = [&]() {
        unlink(ownPath.c_str());
        rmdir(dirTemplate);
    };
    if (ownPath.size() + 1 > sizeof(sockaddr_un::sun_path)) {
        close(fd);
        cleanupDir();
        return {};
    }
    sockaddr_un own;
    memset(&own, 0, sizeof(own));
    own.sun_family = AF_UNIX;
    memcpy(own.sun_path, ownPath.c_str(), ownPath.size() + 1);
    if (bind(fd, reinterpret_cast<sockaddr*>(&own), sizeof(own)) != 0) {
        close(fd);
        cleanupDir();
        return {};
    }
    sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, socketPath.c_str(), socketPath.size() + 1);
    ssize_t sent = -1;
    while (sent < 0) {
        sent = sendto(fd, updateJson.data(), updateJson.size(), 0,
                      reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        if (sent < 0 && errno != EINTR) {
            break;
        }
    }
    if (sent < 0 || static_cast<std::size_t>(sent) != updateJson.size()) {
        close(fd);
        cleanupDir();
        return {};
    }
    pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int ready = -1;
    while (ready < 0) {
        ready = poll(&pfd, 1, timeoutMs);
        if (ready < 0 && errno != EINTR) {
            break;
        }
    }
    if (ready <= 0) {
        close(fd);
        cleanupDir();
        return {};  // timeout or error
    }
    char ack[512];
    ssize_t count = -1;
    while (count < 0) {
        count = recv(fd, ack, sizeof(ack) - 1, 0);
        if (count < 0 && errno != EINTR) {
            break;
        }
    }
    close(fd);
    cleanupDir();
    if (count <= 0) {
        return {};
    }
    return std::string(ack, static_cast<std::size_t>(count));
}

}  // namespace ports
}  // namespace a2ui
