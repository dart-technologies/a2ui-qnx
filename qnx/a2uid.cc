// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "channel_server.h"
#include "resmgr_frontend.h"

#include <cstddef>
#include <memory>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <string>
#include <unordered_map>

#include "endpoint.h"
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
#include "random_salt.h"
#else
#include "runtime_key.h"
#endif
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

// Static for the detached resmgr thread: main's frame must not own anything
// the thread touches. An early channel failure exits main while resmgr may
// still run; stack-owned args/context/registries would dangle.
ResmgrArgs& resmgrArgs() {
    static ResmgrArgs args;
    return args;
}

void* resmgrThread(void* arg) {
    auto* args = static_cast<ResmgrArgs*>(arg);
    return reinterpret_cast<void*>(
        static_cast<intptr_t>(a2ui_qnx::runResmgrFrontend(args->ctx, args->signalPath,
                                                          args->log)));
}

// Typed 1 MiB caps (plain 1024*1024 trips sign/widening checks in both
// directions depending on the comparison partner).
constexpr std::size_t kMaxTableBytes = 1048576;
constexpr long kMaxMbFlag = 1048576;

std::string readFile(const std::string& path, bool& ok) {
    ok = false;
    FILE* file = fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return {};
    }
    // Sized single read: the cap enforces before any byte is trusted, and
    // no second read ever follows a short one. Short/failed reads refuse
    // (partial content never parses).
    struct stat info;
    if (fstat(fileno(file), &info) != 0 || info.st_size < 0 ||
        info.st_size > static_cast<off_t>(kMaxTableBytes)) {
        fclose(file);
        return {};
    }
    std::string text(static_cast<std::size_t>(info.st_size), '\0');
    size_t got = text.empty() ? 0 : fread(text.data(), 1, text.size(), file);
    fclose(file);
    if (got != text.size()) {
        return {};
    }
    ok = true;
    return text;
}

void usage(const char* prog) {
    fprintf(stderr,
            "usage: %s [--demo-allow-client-snapshot] [--signal-dev PATH] "
            "[--verdict-log PATH]"
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
            " [--salt HEX16]"
#endif
            "\n"
            "  --demo-allow-client-snapshot: accept guest-supplied snapshots (demo only)\n"
            "  --signal-dev PATH: trusted signal device (default /dev/a2ui_signals)\n"
            "  --verdict-log PATH: append one JSONL audit line per transaction\n"
            "  --verdict-log-max-mb N: rotate each N MiB (default 8, 0 disables)\n"
            "  --verdict-log-keep N: keep N log files incl. live (default 3)\n"
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
            "  --salt HEX16: projection-registry salt (required: no urandom here)\n"
#endif
            "  --admit-bind-state: also refuse expired tokens or\n"
            "                      tokens superseded by a newer issue or state\n"
            "                      revision (default: pure byte-authenticity)\n"
            "  --actions PATH: OEM action-class table (see schemas/\n"
            "                  action-classes-v1.json; bad file refuses start)\n",
            prog);
}

}  // namespace

int main(int argc, char** argv) {
    bool demoSnapshot = false;
    bool bindAdmit = false;
    std::string signalPath = "/dev/a2ui_signals";
    std::string verdictPath;
    int64_t verdictMaxBytes = a2ui_qnx::VerdictLog::kDefaultMaxBytes;
    int verdictKeep = a2ui_qnx::VerdictLog::kDefaultKeepFiles;
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
    std::string saltHex;
#endif
    std::string actionsPath;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--demo-allow-client-snapshot") == 0) {
            demoSnapshot = true;
        } else if (strcmp(argv[i], "--signal-dev") == 0 && i + 1 < argc) {
            signalPath = argv[++i];
        } else if (strcmp(argv[i], "--verdict-log") == 0 && i + 1 < argc) {
            verdictPath = argv[++i];
        } else if (strcmp(argv[i], "--verdict-log-max-mb") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long mb = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || mb < 0 || mb > kMaxMbFlag) {
                fprintf(stderr, "a2uid: --verdict-log-max-mb needs 0-1048576\n");
                return 2;
            }
            verdictMaxBytes = static_cast<int64_t>(mb) * 1024 * 1024;
        } else if (strcmp(argv[i], "--verdict-log-keep") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long keep = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || keep < 1 || keep > 1000) {
                fprintf(stderr, "a2uid: --verdict-log-keep needs 1-1000\n");
                return 2;
            }
            verdictKeep = static_cast<int>(keep);
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
        } else if (strcmp(argv[i], "--salt") == 0 && i + 1 < argc) {
            saltHex = argv[++i];
#endif
        } else if (strcmp(argv[i], "--admit-bind-state") == 0) {
            bindAdmit = true;
        } else if (strcmp(argv[i], "--actions") == 0 && i + 1 < argc) {
            actionsPath = argv[++i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
    uint64_t salt = 0;
    if (saltHex.empty() || !a2ui::ports::parseSaltHex(saltHex.c_str(), salt)) {
        fprintf(stderr, "a2uid: --salt HEX16 is required (no local entropy)\n");
        return 1;
    }
#else
    static const auto key = a2ui::RuntimeKey::generate();
    if (!key) {
        fprintf(stderr, "a2uid: trusted runtime key unavailable; refusing to start\n");
        return 1;
    }
#endif
    if (demoSnapshot) {
        printf("a2uid: DEMO MODE: trusting client snapshots (--demo-allow-client-snapshot)\n");
        fflush(stdout);
    }
    // Static with the registries above: the resmgr thread's g_log points here.
    static std::unique_ptr<a2ui_qnx::VerdictLog> log;
    if (!verdictPath.empty()) {
        try {
            log = std::make_unique<a2ui_qnx::VerdictLog>(verdictPath, verdictMaxBytes,
                                                         verdictKeep);
        } catch (const std::exception& e) {
            fprintf(stderr, "a2uid: %s\n", e.what());
            return 1;
        }
        printf("a2uid: verdict log at %s\n", verdictPath.c_str());
        fflush(stdout);
    }
    // Static: the detached resmgr thread reaches all of these through its
    // context copy, so main's frame must not own them (see resmgrArgs).
    static a2ui::SignalRegistry registry;
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
    static a2ui::ProjectionRegistry projections(salt);
#else
    static a2ui::ProjectionRegistry projections(*key);
#endif
    std::shared_ptr<a2ui::OverlayActionClasses> overlay;
    if (!actionsPath.empty()) {
        bool ok = false;
        std::string text = readFile(actionsPath, ok);
        std::unordered_map<std::string, a2ui::ActionClass> table;
        if (!ok || !a2ui::OverlayActionClasses::parse(text, table)) {
            fprintf(stderr, "a2uid: refusing to start: bad action table %s\n",
                    actionsPath.c_str());
            return 1;
        }
        size_t entries = table.size();
        overlay = std::make_shared<a2ui::OverlayActionClasses>(std::move(table));
        printf("a2uid: action overlay loaded (%zu entries)\n", entries);
        fflush(stdout);
    }
    a2ui::EndpointContext ctx;
    ctx.allowClientSnapshot = demoSnapshot;
    ctx.signals = &registry;
    ctx.registry = &projections;
    ctx.enforceAdmitBinding = bindAdmit;
    ctx.actionOverlay = std::move(overlay);
    ResmgrArgs& args = resmgrArgs();
    args.ctx = ctx;
    args.signalPath = signalPath;
    args.log = log.get();
    pthread_t resmgr;
    if (pthread_create(&resmgr, nullptr, resmgrThread, &args) != 0) {
        perror("a2uid: pthread_create(resmgr)");
        return 1;
    }
    pthread_detach(resmgr);
    return a2ui_qnx::runChannelServer(ctx, log.get());
}
