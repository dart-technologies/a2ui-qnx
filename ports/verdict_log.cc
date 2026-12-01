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
#include <stdexcept>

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

}  // namespace

VerdictLog::VerdictLog(const std::string& path, int64_t maxBytes, int keepFiles)
    : path_(path), maxBytes_(maxBytes), keepFiles_(keepFiles) {
    if (keepFiles_ < 1) {
        throw std::runtime_error("verdict log needs keepFiles >= 1");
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
}

VerdictLog::~VerdictLog() {
    if (fd_ != -1) {
        close(fd_);
    }
}

// Copies one backup generation. True when the destination holds the
// source's bytes; a missing source is not an error (fresh log).
static bool copyBackup(const std::string& from, const std::string& to) {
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

void VerdictLog::rotateLocked() {
    // Shift oldest-first: path.(keep-1) falls off, path becomes path.1.
    // The live file truncates only after every backup lands; any failure
    // aborts the rotation (the line appends past the cap instead).
    for (int i = keepFiles_ - 1; i >= 1; --i) {
        std::string from = i == 1 ? path_ : path_ + "." + std::to_string(i - 1);
        std::string to = path_ + "." + std::to_string(i);
        if (!copyBackup(from, to)) {
            return;
        }
    }
    if (ftruncate(fd_, 0) == 0) {
        size_ = 0;
    }
}

void VerdictLog::append(const std::string& requestText, const std::string& replyText) {
    try {
        std::string line = formatLine(requestText, replyText);
        std::lock_guard<std::mutex> lock(mutex_);
        if (maxBytes_ > 0 && size_ + static_cast<int64_t>(line.size()) > maxBytes_) {
            rotateLocked();
        }
        const char* ptr = line.data();
        std::size_t left = line.size();
        while (left > 0) {
            ssize_t wrote = write(fd_, ptr, left);
            if (wrote < 0) {
                if (errno == EINTR) {
                    continue;  // a signal is not a lost audit record
                }
                return;
            }
            if (wrote == 0) {
                return;
            }
            ptr += wrote;
            left -= static_cast<std::size_t>(wrote);
        }
        size_ += static_cast<int64_t>(line.size());
        fsync(fd_);
    } catch (const std::exception&) {
        return;
    }
}

std::string VerdictLog::formatLine(const std::string& requestText, const std::string& replyText) {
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
        line["op"] = strOr(request, "op", "drive");
        if (request.contains("surfaceId") && request["surfaceId"].is_string()) {
            line["surface"] = request["surfaceId"].get<std::string>();
        }
        if (request.contains("action") && request["action"].is_string()) {
            line["action"] = request["action"].get<std::string>();
        }
        line["display"] = strOr(reply, "display", "?");
        line["mask"] = reply.contains("mask") && reply["mask"].is_number_integer()
                           ? reply["mask"].get<int>()
                           : -1;
        line["source"] = strOr(reply, "source", "?");
        if (reply.contains("error")) {
            line["error"] = strOr(reply["error"], "category", "?");
        } else if (reply.contains("admit")) {
            line["admit"] = strOr(reply, "admit", "?");
        } else if (reply.contains("decision")) {
            line["decision"] = strOr(reply, "decision", "?");
        } else if (reply.contains("decisions")) {
            line["decisions"] = reply["decisions"];
        }
        return line.dump() + "\n";
    } catch (const std::exception&) {
        return "{\"log\":\"error\",\"detail\":\"unparseable\"}\n";
    }
}

}  // namespace a2ui_qnx
