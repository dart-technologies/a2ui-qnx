// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Minimal blocking byte stream over a POSIX fd (UDS, virtio-serial char
// device, vsock): poll-bounded reads and short-write-safe writes. Used by
// the Linux daemon for accepted connections and by tests/clients driving
// loopback. Does not own the fd.
#include <cstddef>
#include <string>

namespace a2ui {
namespace ports {

class FdStream {
  public:
    // timeoutMs bounds the whole read or write; <= 0 waits indefinitely.
    // For a strict write deadline, pass a nonblocking fd.
    explicit FdStream(int fd, int timeoutMs = 10000) : fd_(fd), timeoutMs_(timeoutMs) {}

    // Reads exactly n bytes. False on timeout, EOF, or error (bytes already
    // read are kept in buf; the stream position is wherever it stopped).
    bool readFully(char* buf, std::size_t n);

    // Writes all n bytes. False on timeout or error.
    bool writeAll(const char* buf, std::size_t n);
    bool writeAll(const std::string& s);

    int fd() const { return fd_; }

  private:
    int fd_;
    int timeoutMs_;
};

}  // namespace ports
}  // namespace a2ui
