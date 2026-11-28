// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_intake.h"
#include "uds_server.h"

#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>
#include <thread>

// verdict_log.h lives in qnx/ (POSIX-only, no QNX headers); the -I path is
// wired in ports/CMakeLists.txt. Follow-up: move it under ports/ so the
// packaging matches the portability.
#include "verdict_log.h"

// a2uid-linux: the Linux/AGL policy service. Same engine and flags as the QNX
// a2uid, different doors: UDS stream socket for drive transactions, UDS
// datagram socket for the trusted signal intake. Guest payloads never carry
// vehicle state; --demo-allow-client-snapshot reopens the legacy loopback
// path for demos and tests, loudly.
namespace {

void usage(const char* prog) {
    fprintf(stderr,
            "usage: %s [--socket PATH] [--signal-dev PATH] [--verdict-log PATH] "
            "[--demo-allow-client-snapshot]\n"
            "  --socket PATH: drive seam (default /tmp/a2ui.sock)\n"
            "  --signal-dev PATH: trusted signal intake (default /tmp/a2ui_signals.sock)\n"
            "  --verdict-log PATH: append one JSONL audit line per transaction\n"
            "  --demo-allow-client-snapshot: accept guest-supplied snapshots (demo only)\n",
            prog);
}

}  // namespace

int main(int argc, char** argv) {
    bool demoSnapshot = false;
    std::string socketPath = "/tmp/a2ui.sock";
    std::string signalPath = "/tmp/a2ui_signals.sock";
    std::string verdictPath;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--demo-allow-client-snapshot") == 0) {
            demoSnapshot = true;
        } else if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
            socketPath = argv[++i];
        } else if (strcmp(argv[i], "--signal-dev") == 0 && i + 1 < argc) {
            signalPath = argv[++i];
        } else if (strcmp(argv[i], "--verdict-log") == 0 && i + 1 < argc) {
            verdictPath = argv[++i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    if (demoSnapshot) {
        printf("a2uid: DEMO MODE: trusting client snapshots (--demo-allow-client-snapshot)\n");
        fflush(stdout);
    }
    std::unique_ptr<a2ui_qnx::VerdictLog> log;
    if (!verdictPath.empty()) {
        try {
            log = std::make_unique<a2ui_qnx::VerdictLog>(verdictPath);
        } catch (const std::exception& e) {
            fprintf(stderr, "a2uid: %s\n", e.what());
            return 1;
        }
        printf("a2uid: verdict log at %s\n", verdictPath.c_str());
        fflush(stdout);
    }
    a2ui::SignalRegistry registry;
    a2ui::EndpointContext ctx;
    ctx.allowClientSnapshot = demoSnapshot;
    ctx.signals = &registry;
    a2ui::ports::AuditSink audit;
    if (log) {
        a2ui_qnx::VerdictLog* raw = log.get();
        audit = [raw](const std::string& request, const std::string& reply) {
            raw->append(request, reply);
        };
    }
    std::thread intake(a2ui::ports::runSignalIntake, &registry, signalPath);
    intake.detach();
    return a2ui::ports::runUdsServer(ctx, socketPath, audit);
}
