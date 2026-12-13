// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Append-only JSONL audit log: one line per transaction, pairing what the
// guest asked with what the policy decided. POSIX file IO only (no QNX
// headers) so the host unit tests exercise the real code. Daemons queue
// bounded, redacted summaries for a single writer; synchronous callers can
// opt out of the worker.
// Lives in ports/ (portable); the a2ui_qnx namespace marks it as the
// daemon-layer type, shared by the QNX and Linux daemons.
//
// Rotation: the live file is `path`, backups `path.1` (newest) through
// `path.(keepFiles-1)` (oldest). When an append would cross maxBytes, the
// chain shifts and the live file truncates in place (inode-stable: tail
// -F followers survive rotation). The shift copies instead of renaming:
// rename() chains never advanced on QNX /dev/shmem (observed), while
// open/read/write/unlink/ftruncate all work there. Crash-safe: the live
// file truncates only after every backup lands, so at most one backup
// generation is at risk, never the live line being written.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <sys/types.h>

namespace a2ui_qnx {

class VerdictLog {
  public:
    // Default cap: 8 MiB x 3 files (24 MiB worst case — safe on RAM-backed
    // /tmp as well as small headunit partitions).
    static constexpr int64_t kDefaultMaxBytes = 8LL * 1024 * 1024;
    static constexpr int kDefaultKeepFiles = 3;
    static constexpr std::size_t kDefaultPending = 64;
    static constexpr std::size_t kMaxPending = 256;
    struct Io {
        std::function<ssize_t(int, const void*, std::size_t)> write;
        std::function<int(int)> sync;
    };

    // Throws std::runtime_error when path cannot be opened (fail fast: a
    // daemon started with --verdict-log that cannot log must not run blind),
    // or when keepFiles < 1. maxBytes <= 0 disables rotation (unbounded).
    explicit VerdictLog(const std::string& path, int64_t maxBytes = kDefaultMaxBytes,
                        int keepFiles = kDefaultKeepFiles, std::size_t pending = 0, Io io = {});
    ~VerdictLog();

    VerdictLog(const VerdictLog&) = delete;
    VerdictLog& operator=(const VerdictLog&) = delete;

    // Drops a line rather than waiting for a full queue or exceeding maxBytes.
    void append(const std::string& requestText, const std::string& replyText);
    uint64_t dropped() const { return dropped_.load(); }

    // The line that would be appended, exposed for tests.
    static std::string formatLine(const std::string& requestText, const std::string& replyText,
                                  bool redact = false);

  private:
    bool rotate();
    bool writeLine(const std::string& line);
    void writePending();

    std::string path_;
    int64_t maxBytes_ = kDefaultMaxBytes;
    int keepFiles_ = kDefaultKeepFiles;
    int64_t size_ = 0;
    int fd_ = -1;
    const std::size_t capacity_;
    Io io_;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::deque<std::string> pending_;
    bool stop_ = false;
    std::atomic<uint64_t> dropped_{0};
    std::thread writer_;
};

}  // namespace a2ui_qnx
