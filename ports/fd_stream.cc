// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "fd_stream.h"

#include <errno.h>
#include <poll.h>
#include <unistd.h>

#include <chrono>

namespace a2ui {
namespace ports {

namespace {

using Clock = std::chrono::steady_clock;

Clock::time_point deadlineAfter(int timeoutMs) {
    return timeoutMs > 0 ? Clock::now() + std::chrono::milliseconds(timeoutMs)
                         : Clock::time_point::max();
}

bool pollFor(int fd, short events, Clock::time_point deadline) {
    pollfd pfd;
    pfd.fd = fd;
    pfd.events = events;
    pfd.revents = 0;
    for (;;) {
        int timeoutMs = -1;
        if (deadline != Clock::time_point::max()) {
            const auto remaining = deadline - Clock::now();
            if (remaining <= Clock::duration::zero()) {
                return false;
            }
            timeoutMs = static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(remaining)
                                             .count());
        }
        int ready = poll(&pfd, 1, timeoutMs);
        if (ready > 0) {
            return (pfd.revents & (POLLERR | POLLNVAL)) == 0;
        }
        if (ready == 0) {
            return false;  // timeout
        }
        if (errno != EINTR) {
            return false;
        }
    }
}

}  // namespace

bool FdStream::readFully(char* buf, std::size_t n) {
    std::size_t got = 0;
    const auto deadline = deadlineAfter(timeoutMs_);
    while (got < n) {
        if (!pollFor(fd_, POLLIN, deadline)) {
            return false;
        }
        ssize_t count = read(fd_, buf + got, n - got);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return false;
        }
        if (count == 0) {
            return false;  // EOF mid-frame
        }
        got += static_cast<std::size_t>(count);
    }
    return true;
}

bool FdStream::writeAll(const char* buf, std::size_t n) {
    std::size_t sent = 0;
    const auto deadline = deadlineAfter(timeoutMs_);
    while (sent < n) {
        if (!pollFor(fd_, POLLOUT, deadline)) {
            return false;
        }
        ssize_t count = write(fd_, buf + sent, n - sent);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            return false;
        }
        if (count == 0) {
            return false;
        }
        sent += static_cast<std::size_t>(count);
    }
    return true;
}

bool FdStream::writeAll(const std::string& s) {
    return writeAll(s.data(), s.size());
}

}  // namespace ports
}  // namespace a2ui
