#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
int entropy = -1;
unsigned reads = 0;
}

extern "C" int __real_open(const char*, int, ...);
extern "C" int __real_fstat(int, struct stat*);
extern "C" ssize_t __real_read(int, void*, size_t);

extern "C" int __wrap_open(const char* path, int flags, ...) {
    if ((flags & O_CREAT) != 0) {
        va_list args;
        va_start(args, flags);
        const auto mode = va_arg(args, mode_t);
        va_end(args);
        return __real_open(path, flags, mode);
    }
    const int fd = __real_open(path, flags);
    if (std::strcmp(path, "/dev/random") == 0) entropy = fd;
    return fd;
}

extern "C" int __wrap_fstat(int fd, struct stat* info) {
    const int result = __real_fstat(fd, info);
    const char* fault = std::getenv("HV_ENTROPY_FAULT");
    if (result == 0 && fd == entropy && fault != nullptr &&
        std::strcmp(fault, "non-character") == 0) {
        info->st_mode = (info->st_mode & ~S_IFMT) | S_IFREG;
        std::fprintf(stderr, "entropy fixture: non-character fstat result\n");
    }
    return result;
}

extern "C" ssize_t __wrap_read(int fd, void* buffer, size_t size) {
    const char* fault = std::getenv("HV_ENTROPY_FAULT");
    if (fd == entropy && fault != nullptr) {
        if (std::strcmp(fault, "short-eof") == 0) {
            if (reads++ == 0 && size > 1) {
                const auto partial = __real_read(fd, buffer, 1);
                std::fprintf(stderr, "entropy fixture: first read returned %zd of %zu bytes\n",
                             partial, size);
                if (partial != 1) std::exit(3);
                return partial;
            }
            std::fprintf(stderr, "entropy fixture: EOF after partial read\n");
            return 0;
        }
        if (std::strcmp(fault, "io-error") == 0) {
            std::fprintf(stderr, "entropy fixture: injected EIO\n");
            errno = EIO;
            return -1;
        }
    }
    return __real_read(fd, buffer, size);
}
