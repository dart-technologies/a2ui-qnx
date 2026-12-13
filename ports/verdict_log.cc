// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "verdict_log.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <utility>

#include "bounded_json.h"
#include "transaction_server.h"

namespace a2ui_qnx {
namespace {

int64_t steadyNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

std::string strOr(const a2ui::Json& obj, const char* key, const char* fallback) {
    auto it = obj.find(key);
    if (it != obj.end() && it->is_string()) {
        return it->get<std::string>();
    }
    return fallback;
}

// Copies one backup generation. True when the destination holds the
// source's bytes; a missing source is not an error (fresh log).
bool copyBackup(const std::string& from, const std::string& to) {
    int inFd = open(from.c_str(), O_RDONLY | O_CLOEXEC);
    if (inFd == -1) {
        return errno == ENOENT;
    }
    int outFd = open(to.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (outFd == -1) {
        close(inFd);
        return false;
    }
    char buf[8192];
    bool ok = true;
    for (;;) {
        ssize_t count = read(inFd, buf, sizeof(buf));
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            ok = false;
            break;
        }
        if (count == 0) {
            break;
        }
        const char* ptr = buf;
        std::size_t left = static_cast<std::size_t>(count);
        while (left > 0) {
            ssize_t wrote = write(outFd, ptr, left);
            if (wrote < 0) {
                if (errno == EINTR) {
                    continue;
                }
                ok = false;
                break;
            }
            if (wrote == 0) {
                ok = false;
                break;
            }
            ptr += wrote;
            left -= static_cast<std::size_t>(wrote);
        }
        if (!ok) {
            break;
        }
    }
    if (ok) {
        fsync(outFd);
    }
    close(inFd);
    close(outFd);
    return ok;
}

}  // namespace

VerdictLog::VerdictLog(const std::string& path, int64_t maxBytes, int keepFiles,
                       std::size_t pending, Io io)
    : path_(path), maxBytes_(maxBytes), keepFiles_(keepFiles), capacity_(pending),
      io_(std::move(io)) {
    if (keepFiles_ < 1) {
        throw std::runtime_error("verdict log needs keepFiles >= 1");
    }
    if (pending > kMaxPending || (pending != 0 && maxBytes <= 0)) {
        throw std::runtime_error("async verdict log needs finite queue and disk limits");
    }
    fd_ = open(path_.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd_ == -1) {
        throw std::runtime_error(std::string("verdict log open failed: ") + strerror(errno));
    }
    // Seed from fstat: reopening a non-empty log must not reset the cap.
    struct stat info;
    if (fstat(fd_, &info) == 0 && info.st_size > 0) {
        size_ = static_cast<int64_t>(info.st_size);
    }
    if (capacity_ != 0) {
        try {
            writer_ = std::thread(&VerdictLog::writePending, this);
        } catch (...) {
            close(fd_);
            throw;
        }
    }
}

VerdictLog::~VerdictLog() {
    if (writer_.joinable()) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        ready_.notify_one();
        writer_.join();
    }
    if (fd_ != -1) {
        close(fd_);
    }
}

bool VerdictLog::rotate() {
    // Shift oldest-first: path.(keep-1) falls off, path becomes path.1.
    // The live file truncates only after every backup lands; any failure
    // aborts the rotation and the pending line is dropped.
    for (int i = keepFiles_ - 1; i >= 1; --i) {
        std::string from = i == 1 ? path_ : path_ + "." + std::to_string(i - 1);
        std::string to = path_ + "." + std::to_string(i);
        if (!copyBackup(from, to)) {
            return false;
        }
    }
    if (ftruncate(fd_, 0) != 0) {
        return false;
    }
    size_ = 0;
    return true;
}

void VerdictLog::append(const std::string& requestText, const std::string& replyText) {
    try {
        std::string line = formatLine(requestText, replyText, capacity_ != 0);
        std::lock_guard<std::mutex> lock(mutex_);
        if (capacity_ == 0) {
            if (!writeLine(line)) {
                ++dropped_;
            }
        } else if (pending_.size() == capacity_ || line.size() > 512) {
            ++dropped_;
        } else {
            pending_.push_back(std::move(line));
            ready_.notify_one();
        }
    } catch (const std::exception&) {
        ++dropped_;
    }
}

void VerdictLog::writePending() {
    uint64_t reported = 0;
    auto nextReport = std::chrono::steady_clock::now();
    auto reportDrops = [&] {
        const auto lost = dropped();
        if (lost != reported) {
            fprintf(stderr, "a2uid: dropped %llu verdict records\n",
                    static_cast<unsigned long long>(lost));
            reported = lost;
        }
    };
    for (;;) {
        std::string line;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            ready_.wait(lock, [this] { return stop_ || !pending_.empty(); });
            if (pending_.empty()) {
                break;
            }
            line = std::move(pending_.front());
            pending_.pop_front();
        }
        try {
            if (!writeLine(line)) {
                ++dropped_;
            }
        } catch (const std::exception&) {
            ++dropped_;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= nextReport && dropped() != reported) {
            reportDrops();
            nextReport = now + std::chrono::seconds(1);
        }
    }
    reportDrops();
}

bool VerdictLog::writeLine(const std::string& line) {
    if (maxBytes_ > 0 &&
        (static_cast<int64_t>(line.size()) > maxBytes_ ||
         (size_ > maxBytes_ - static_cast<int64_t>(line.size()) && !rotate()))) {
        return false;
    }
    const char* ptr = line.data();
    std::size_t left = line.size();
    while (left > 0) {
        ssize_t wrote = io_.write ? io_.write(fd_, ptr, left) : write(fd_, ptr, left);
        if (wrote < 0 && errno == EINTR) {
            continue;
        }
        if (wrote <= 0) {
            return false;
        }
        ptr += wrote;
        left -= static_cast<std::size_t>(wrote);
        size_ += wrote;
    }
    return (io_.sync ? io_.sync(fd_) : fsync(fd_)) == 0;
}

std::string VerdictLog::formatLine(const std::string& requestText, const std::string& replyText,
                                   bool redact) {
    try {
        // The request may be hostile garbage (that is often the story); the
        // reply is ours and always parses. Never let the former hide the
        // latter.
        a2ui::Json request = a2ui::Json::object();
        try {
            request = a2ui::BoundedJsonParser::parse(requestText);
        } catch (const std::exception&) {  // NOLINT: hostile requests degrade by design
        }
        // Replies legitimately run to 256 KiB / tens of thousands of nodes;
        // parsing them under request limits would degrade valid verdicts.
        // maxKeysPerObject covers a flat decisions object at the projection
        // cap (1000 components) with headroom, inside the node budget.
        a2ui::JsonLimits replyLimits;
        replyLimits.maxBytes = a2ui::kMaxReplyBytes;
        replyLimits.maxNodes = 32768;
        replyLimits.maxStringBytes = 65536;
        replyLimits.maxKeysPerObject = 2048;
        a2ui::Json reply = a2ui::BoundedJsonParser::parse(replyText, replyLimits);
        a2ui::Json line = a2ui::Json::object();
        line["tMonoNs"] = steadyNs();
        const auto op = strOr(request, "op", "drive");
        line["op"] = !redact || op == "drive" || op == "admit" || op == "invoke" ? op : "?";
        if (!redact && request.contains("surfaceId") && request["surfaceId"].is_string()) {
            line["surface"] = request["surfaceId"].get<std::string>();
        }
        if (!redact && request.contains("action") && request["action"].is_string()) {
            line["action"] = request["action"].get<std::string>();
        }
        if (!redact) {
            line["display"] = strOr(reply, "display", "?");
        }
        line["mask"] = reply.contains("mask") && reply["mask"].is_number_integer()
                           ? reply["mask"].get<int>()
                           : -1;
        line["source"] = strOr(reply, "source", "?");
        if (reply.contains("error")) {
            line["error"] = strOr(reply["error"], "category", "?");
        } else if (reply.contains("admit")) {
            line["admit"] = strOr(reply, "admit", "?");
        } else if (reply.contains("execute")) {
            line["execute"] = strOr(reply, "execute", "?");
        } else if (reply.contains("decision")) {
            line["decision"] = strOr(reply, "decision", "?");
        } else if (reply.contains("decisions")) {
            if (redact) {
                auto counts = a2ui::Json{{"ALLOW", 0}, {"CONFIRM", 0}, {"REFUSE", 0}};
                for (const auto& decision : reply["decisions"]) {
                    if (decision.is_string()) {
                        const auto& value = decision.get_ref<const std::string&>();
                        if (counts.contains(value)) {
                            counts[value] = counts[value].get<int>() + 1;
                        }
                    }
                }
                line["decisionCounts"] = std::move(counts);
            } else {
                line["decisions"] = reply["decisions"];
            }
        }
        return line.dump() + "\n";
    } catch (const std::exception&) {
        return "{\"log\":\"error\",\"detail\":\"unparseable\"}\n";
    }
}

}  // namespace a2ui_qnx
