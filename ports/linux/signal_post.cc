// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_post.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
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
    // AF_UNIX datagram clients must bind a pathname to receive the ack.
    static int seq = 0;
    char ownPath[128];
    snprintf(ownPath, sizeof(ownPath), "/tmp/a2ui-post-%d-%d.sock", static_cast<int>(getpid()),
             ++seq);
    sockaddr_un own;
    memset(&own, 0, sizeof(own));
    own.sun_family = AF_UNIX;
    strcpy(own.sun_path, ownPath);
    unlink(ownPath);
    if (bind(fd, reinterpret_cast<sockaddr*>(&own), sizeof(own)) != 0) {
        close(fd);
        return {};
    }
    sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    memcpy(addr.sun_path, socketPath.c_str(), socketPath.size() + 1);
    ssize_t sent =
        sendto(fd, updateJson.data(), updateJson.size(), 0, reinterpret_cast<sockaddr*>(&addr),
               sizeof(addr));
    if (sent < 0 || static_cast<std::size_t>(sent) != updateJson.size()) {
        close(fd);
        unlink(ownPath);
        return {};
    }
    pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int ready = poll(&pfd, 1, timeoutMs);
    if (ready <= 0) {
        close(fd);
        unlink(ownPath);
        return {};  // timeout or error
    }
    char ack[512];
    ssize_t count = recv(fd, ack, sizeof(ack) - 1, 0);
    close(fd);
    unlink(ownPath);
    if (count <= 0) {
        return {};
    }
    return std::string(ack, static_cast<std::size_t>(count));
}

}  // namespace ports
}  // namespace a2ui
