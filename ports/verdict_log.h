// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Append-only JSONL audit log: one line per transaction, pairing what the
// guest asked with what the policy decided. POSIX file IO only (no QNX
// headers) so the host unit tests exercise the real code. fsync per line:
// slow enough to notice in benchmarks, correct enough for an audit trail.
// Internally locked: the channel and resmgr threads share one instance.
// Lives in ports/ (portable); the a2ui_qnx namespace marks it as the
// daemon-layer type, shared by the QNX and Linux daemons.
#include <mutex>
#include <string>

namespace a2ui_qnx {

class VerdictLog {
  public:
    // Throws std::runtime_error when path cannot be opened (fail fast: a
    // daemon started with --verdict-log that cannot log must not run blind).
    explicit VerdictLog(const std::string& path);
    ~VerdictLog();

    VerdictLog(const VerdictLog&) = delete;
    VerdictLog& operator=(const VerdictLog&) = delete;

    // Appends one line; never throws (a logging failure must not fail the
    // transaction it records).
    void append(const std::string& requestText, const std::string& replyText);

    // The line that would be appended, exposed for tests.
    static std::string formatLine(const std::string& requestText, const std::string& replyText);

  private:
    int fd_ = -1;
    std::mutex mutex_;
};

}  // namespace a2ui_qnx
