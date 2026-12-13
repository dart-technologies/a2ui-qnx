// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "runtime_key.h"

#include <cerrno>
#include <new>

#if defined(__linux__)
#include <sys/random.h>
#elif defined(__APPLE__)
#include <sys/random.h>
#elif defined(__QNXNTO__)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#error "No trusted entropy implementation for this platform"
#endif

namespace a2ui {
namespace {

bool fill(RuntimeKey::Bytes& bytes) {
#if defined(__APPLE__)
    static_assert(RuntimeKey::kSize <= 256, "getentropy request is too large");
    int rc;
    do {
        rc = getentropy(bytes.data(), bytes.size());
    } while (rc == -1 && errno == EINTR);
    return rc == 0;
#else
#if defined(__QNXNTO__)
    const int fd = open("/dev/random", O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return false;
    }
    struct stat info {};
    if (fstat(fd, &info) != 0 || !S_ISCHR(info.st_mode)) {
        close(fd);
        return false;
    }
#endif
    std::size_t offset = 0;
    while (offset < bytes.size()) {
#if defined(__linux__)
        const auto count = getrandom(bytes.data() + offset, bytes.size() - offset, 0);
#else
        const auto count = read(fd, bytes.data() + offset, bytes.size() - offset);
#endif
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            break;
        }
        offset += static_cast<std::size_t>(count);
    }
#if defined(__QNXNTO__)
    if (close(fd) != 0) {
        return false;
    }
#endif
    return offset == bytes.size();
#endif
}

}  // namespace

std::unique_ptr<const RuntimeKey> RuntimeKey::generate() {
    std::unique_ptr<RuntimeKey> key(new (std::nothrow) RuntimeKey);
    if (!key || !fill(key->bytes_)) {
        return nullptr;
    }
    return key;
}

}  // namespace a2ui
