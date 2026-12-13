#include <cstdio>
#include <fcntl.h>
#include <secpol/secpol.h>
#include <unistd.h>

extern "C" int __real_secpol_transition_type(secpol_file_t*, const char*, unsigned);

extern "C" int __wrap_secpol_transition_type(secpol_file_t* handle, const char* name,
                                             unsigned flags) {
    std::puts("HV_PAUSED_BEFORE_DROP");
    std::fflush(stdout);
    const int marker = open("/tmp/hv-paused", O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (marker == -1) { std::perror("open pause marker"); return -1; }
    close(marker);
    sleep(8);
    return __real_secpol_transition_type(handle, name, flags);
}
