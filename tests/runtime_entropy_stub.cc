// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include <cerrno>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <sys/types.h>

extern "C" ssize_t __wrap_getrandom(void* bytes, std::size_t size, unsigned int flags) {
    static constexpr char kTestKey[] = "runtime-key-test-only-0123456789";
    static_assert(sizeof(kTestKey) - 1 == 32);
    static std::size_t offset = 0;
    if (flags != 0 || size != sizeof(kTestKey) - 1 - offset ||
        (offset != 0 && std::getenv("A2UI_TEST_ENTROPY_FAIL"))) {
        errno = EIO;
        return -1;
    }
    const std::size_t count = offset == 0 ? 8 : size;
    std::memcpy(bytes, kTestKey + offset, count);
    offset += count;
    return static_cast<ssize_t>(count);
}
