// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include <errno.h>
#include <fcntl.h>
#include <secpol/secpol.h>
#include <stdio.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <unistd.h>

namespace {

bool denied(const char* operation, bool failed, int err) {
    const bool pass = failed && (err == EACCES || err == EPERM);
    printf("%s: %s (errno=%d)\n", operation, pass ? "DENIED" : "FAIL", err);
    return pass;
}

bool checkOpen(const char* path, int flags, const char* label) {
    const int fd = open(path, flags | O_CLOEXEC);
    const int err = fd == -1 ? errno : 0;
    if (fd != -1) {
        close(fd);
    }
    return denied(label, fd == -1, err);
}

bool checkPublicChannel(const char* label) {
    const int chid = ChannelCreate(0);
    const int err = chid == -1 ? errno : 0;
    if (chid != -1) {
        ChannelDestroy(chid);
    }
    return denied(label, chid == -1, err);
}

}  // namespace

int main(int argc, char** argv) {
    constexpr char initType[] = "a2ui_init_t";
    if (argc != 2 || argv[1][0] != '/' || getuid() == 0 || geteuid() == 0 ||
        secpol_get_type_id(nullptr, initType) == SECPOL_INVALID_TYPE) {
        fputs("usage: run secpol_probe FOREIGN_FIXTURE as the non-root a2ui_run_t identity\n",
              stderr);
        return 2;
    }
    bool pass = checkOpen(argv[1], O_RDONLY, "foreign fixture read");
    pass &= checkOpen(argv[1], O_WRONLY, "foreign fixture write");
    pass &= checkPublicChannel("public channel before reacquisition");
    const int rc = procmgr_ability(
        0, PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PUBLIC_CHANNEL,
        PROCMGR_AID_EOL);
    printf("public_channel allow request: procmgr_ability=%d\n", rc);
    pass &= checkPublicChannel("public channel after reacquisition");
    const int transition = secpol_transition_type(nullptr, initType, SECPOL_TYPE_NAME);
    printf("bootstrap type transition: %s (errno=%d)\n",
           transition == -1 ? "REFUSED" : "FAIL", transition == -1 ? errno : 0);
    pass &= transition == -1;
    const int uidChange = setuid(0);
    pass &= denied("setuid(0)", uidChange == -1, uidChange == -1 ? errno : 0);
    return pass ? 0 : 1;
}
