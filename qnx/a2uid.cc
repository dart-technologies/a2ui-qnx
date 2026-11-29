// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "channel_server.h"
#include "resmgr_frontend.h"

#include <memory>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "endpoint.h"
#include "signal_registry.h"
#include "verdict_log.h"

// a2uid: the QNX policy service. One engine (core/), three doors: the channel
// server on the main thread, the /dev/a2ui resmgr frontend plus the trusted
// /dev/a2ui_signals intake on a worker thread. Guest payloads never carry
// vehicle state (see EndpointContext); --demo-allow-client-snapshot reopens
// the legacy loopback path for demos and tests, loudly.
namespace {

struct ResmgrArgs {
    a2ui::EndpointContext ctx;
    std::string signalPath;
    a2ui_qnx::VerdictLog* log = nullptr;
};

void* resmgrThread(void* arg) {
    auto* args = static_cast<ResmgrArgs*>(arg);
    return reinterpret_cast<void*>(
        static_cast<intptr_t>(a2ui_qnx::runResmgrFrontend(args->ctx, args->signalPath,
                                                          args->log)));
}

void usage(const char* prog) {
    fprintf(stderr,
            "usage: %s [--demo-allow-client-snapshot] [--signal-dev PATH] "
            "[--verdict-log PATH]\n"
            "  --demo-allow-client-snapshot: accept guest-supplied snapshots (demo only)\n"
            "  --signal-dev PATH: trusted signal device (default /dev/a2ui_signals)\n"
            "  --verdict-log PATH: append one JSONL audit line per transaction\n",
            prog);
}

}  // namespace

int main(int argc, char** argv) {
    bool demoSnapshot = false;
    std::string signalPath = "/dev/a2ui_signals";
    std::string verdictPath;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--demo-allow-client-snapshot") == 0) {
            demoSnapshot = true;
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
    ResmgrArgs args{ctx, signalPath, log.get()};
    pthread_t resmgr;
    if (pthread_create(&resmgr, nullptr, resmgrThread, &args) != 0) {
        perror("a2uid: pthread_create(resmgr)");
        return 1;
    }
    pthread_detach(resmgr);
    return a2ui_qnx::runChannelServer(ctx, log.get());
}
