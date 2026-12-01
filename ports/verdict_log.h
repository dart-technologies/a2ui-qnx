// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Append-only JSONL audit log: one line per transaction, pairing what the
// guest asked with what the policy decided. POSIX file IO only (no QNX
// headers) so the host unit tests exercise the real code. fsync per line:
// slow enough to notice in benchmarks, correct enough for an audit trail.
// Internally locked: the channel and resmgr threads share one instance.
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
#include <cstdint>
#include <mutex>
#include <string>

namespace a2ui_qnx {

class VerdictLog {
  public:
    // Default cap: 8 MiB x 3 files (24 MiB worst case — safe on RAM-backed
    // /tmp as well as small headunit partitions).
    static constexpr int64_t kDefaultMaxBytes = 8LL * 1024 * 1024;
    static constexpr int kDefaultKeepFiles = 3;

    // Throws std::runtime_error when path cannot be opened (fail fast: a
    // daemon started with --verdict-log that cannot log must not run blind),
    // or when keepFiles < 1. maxBytes <= 0 disables rotation (unbounded).
    explicit VerdictLog(const std::string& path, int64_t maxBytes = kDefaultMaxBytes,
                        int keepFiles = kDefaultKeepFiles);
    ~VerdictLog();

    VerdictLog(const VerdictLog&) = delete;
    VerdictLog& operator=(const VerdictLog&) = delete;

    // Appends one line; never throws (a logging failure must not fail the
    // transaction it records). If the backup shift fails, the line still
    // appends past the cap: for an audit trail, a complete oversized log
    // beats a bounded one with holes. Only an unwritable disk drops lines.
    void append(const std::string& requestText, const std::string& replyText);

    // The line that would be appended, exposed for tests.
    static std::string formatLine(const std::string& requestText, const std::string& replyText);

  private:
    void rotateLocked();

    std::string path_;
    int64_t maxBytes_ = kDefaultMaxBytes;
    int keepFiles_ = kDefaultKeepFiles;
    int64_t size_ = 0;
    int fd_ = -1;
    std::mutex mutex_;
};

}  // namespace a2ui_qnx
