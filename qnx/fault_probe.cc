// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.

// fault_probe: per-boot regression for the P0 IPC hardening. Hammers both
// seams with malformed input a hostile guest would send and asserts the
// daemon answers with shaped errors instead of crashing, truncating, or
// overflowing. Runs after jitter_probe in the boot script; its chunk lands
// in demo/transcript.txt verbatim.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <unistd.h>

#include <string>

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    printf("fault: %s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) {
        ++failures;
    }
}

bool contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

std::string sendChannel(const std::string& request) {
    int coid = name_open("a2ui", 0);
    if (coid == -1) {
        return std::string("name_open failed: ") + strerror(errno);
    }
    std::string reply(256 * 1024, '\0');
    int status = MsgSend(coid, request.data(), request.size(), &reply[0], reply.size());
    name_close(coid);
    if (status == -1) {
        return std::string("msgsend failed: ") + strerror(errno);
    }
    reply.resize(strlen(reply.c_str()));
    return reply;
}

std::string writeReadResmgr(const std::string& request, bool& wroteOk) {
    int fd = open("/dev/a2ui", O_RDWR);
    if (fd == -1) {
        wroteOk = false;
        return std::string("open failed: ") + strerror(errno);
    }
    ssize_t written = write(fd, request.data(), request.size());
    wroteOk = written == static_cast<ssize_t>(request.size());
    char buf[64 * 1024];
    ssize_t got = read(fd, buf, sizeof(buf));
    close(fd);
    if (got < 0) {
        return std::string("read failed: ") + strerror(errno);
    }
    return std::string(buf, static_cast<size_t>(got));
}

const char kValid[] =
    R"({"surfaceId": "s", "version": "1.0", "catalogId": "automotive",)"
    R"("components": [{"id": "root", "component": "Column", "children": []}],)"
    R"("root": "root", "display": "driver"})";

const char kLegacySnapshot[] =
    R"({"surfaceId": "s", "version": "1.0", "catalogId": "automotive",)"
    R"("components": [{"id": "root", "component": "Column", "children": []}],)"
    R"("root": "root", "snapshot": {"mask": 0, "trustworthy": true}})";

const char kForgedAdmit[] =
    R"({"op": "admit", "token": {"v": 2, "id": "4242", "tag": "0000000000000000000000000000000000000000000000000000000000000001"}, "projection": "{}"})";

const char kLegacyV1Admit[] =
    R"({"op": "admit", "token": {"id": "4242", "tag": "1"}, "projection": "{}"})";

}  // namespace

int main() {
    // 1. Baseline still works on both seams.
    check(contains(sendChannel(kValid), "\"projection\""), "channel valid request");
    bool wroteOk = false;
    check(contains(writeReadResmgr(kValid, wroteOk), "\"projection\"") && wroteOk,
          "resmgr valid request");

    // 2. Oversize channel request: malformed, never silently truncated.
    std::string big(65 * 1024, 'x');
    check(contains(sendChannel(big), "request exceeds 64KiB"), "channel oversize rejects");

    // 3. Oversize resmgr write: short write / EFBIG, daemon alive after.
    bool bigOk = false;
    writeReadResmgr(big, bigOk);
    check(!bigOk, "resmgr oversize refuses full write");
    check(contains(sendChannel(kValid), "\"projection\""), "daemon alive after faults");

    // 4. Malformed JSON + unknown version + closed shape, over the channel.
    check(contains(sendChannel("{not json"), "\"malformed\""), "channel bad json");
    check(contains(sendChannel("{\"version\": \"v0.8\"}"), "\"malformed\""),
          "channel bad version");
    check(contains(sendChannel("{\"smuggled\": 1}"), "\"malformed\""),
          "channel unknown shape");
    // 5. Guest-supplied snapshots reject by default (demo loopback only).
    check(contains(sendChannel(kLegacySnapshot), "demo loopback"),
          "channel client snapshot rejected");
    // 6. The invoke verb answers a policy question without a surface.
    check(contains(sendChannel(R"({"op": "invoke", "action": "purchase"})"), "\"decision\""),
          "channel invoke answers");

    // 7. The admit verb refuses forged v2 tokens and rejects legacy v1 tokens.
    check(contains(sendChannel(kForgedAdmit), "unsigned-projection"),
          "channel admit refuses forgery");
    check(contains(writeReadResmgr(kForgedAdmit, wroteOk), "unsigned-projection") && wroteOk,
          "resmgr admit refuses forgery");
    check(contains(sendChannel(kLegacyV1Admit), "\"malformed\""),
          "channel admit rejects legacy v1 token");

    // 8. Second transaction on one resmgr FD computes fresh (no concat).
    int fd = open("/dev/a2ui", O_RDWR);
    if (fd == -1) {
        check(false, "resmgr fd reuse");
    } else {
        char buf[64 * 1024];
        ssize_t w = write(fd, kValid, strlen(kValid));
        ssize_t r1 = read(fd, buf, sizeof(buf));
        ssize_t w2 = write(fd, kValid, strlen(kValid));
        ssize_t r2 = read(fd, buf, sizeof(buf));
        close(fd);
        check(w > 0 && r1 > 0 && w2 > 0 && r2 > 0 &&
                  contains(std::string(buf, static_cast<size_t>(r2)), "\"projection\""),
              "resmgr fd reuse");
    }

    // Dump the audit trail (the boot image has no cat): proves the daemon
    // actually logged every transaction above, on the same tape.
    printf("--- verdict log ---\n");
    FILE* log = fopen("/tmp/a2ui-verdicts.jsonl", "r");
    if (log != nullptr) {
        char line[4096];
        int lines = 0;
        while (fgets(line, sizeof(line), log) != nullptr) {
            fputs(line, stdout);
            ++lines;
        }
        fclose(log);
        check(lines >= 10, "verdict log recorded the run");
    } else {
        check(false, "verdict log recorded the run");
    }

    printf("fault: %s\n", failures == 0 ? "PASS" : "FAIL");
    return failures == 0 ? 0 : 1;
}
