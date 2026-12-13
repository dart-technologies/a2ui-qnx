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
#ifdef A2UI_SECPOL
#include <unistd.h>
#endif

#include <string>
#include <unordered_map>

#include "endpoint.h"
#if defined(A2UI_LEGACY_QNX_DEMO_SALT) && (defined(A2UI_HARDENED_PROFILE) || defined(A2UI_SECPOL))
#error "The hardened profile requires a trusted runtime key"
#endif
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
#include "monocypher.h"
#include "random_salt.h"
#else
#include "runtime_key.h"
#endif
#ifdef A2UI_SECPOL
#include "public_channel.h"
#include "request_permission.h"
#endif
#include "signal_registry.h"
#include "verdict_log.h"

// a2uid: the QNX policy service. One engine (core/), three doors: the channel
// server, the /dev/a2ui resmgr frontend plus the trusted /dev/a2ui_signals
// intake. Guest payloads never carry
// vehicle state (see EndpointContext); --demo-allow-client-snapshot reopens
// the legacy loopback path for demos and tests, loudly.
namespace {

struct ServerArgs {
    a2ui::EndpointContext ctx;
#ifdef A2UI_SECPOL
    int chid = -1;
#else
    std::string signalPath;
#endif
    a2ui_qnx::VerdictLog* log = nullptr;
    std::size_t maxTransactions = a2ui::kMaxPendingTransactions;
};

// Static for the detached server thread, which may still run while main exits.
ServerArgs& serverArgs() {
    static ServerArgs args;
    return args;
}

#ifdef A2UI_SECPOL
void* channelThread(void* arg) {
    auto* args = static_cast<ServerArgs*>(arg);
    return reinterpret_cast<void*>(
        static_cast<intptr_t>(a2ui_qnx::runChannelServer(args->chid, args->ctx, args->log)));
}
#else
void* resmgrThread(void* arg) {
    auto* args = static_cast<ServerArgs*>(arg);
    return reinterpret_cast<void*>(
        static_cast<intptr_t>(a2ui_qnx::runResmgrFrontend(args->ctx, args->signalPath,
                                                          args->log, args->maxTransactions)));
}
#endif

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
            "  --verdict-log-max-mb N: rotate each N MiB (default 8)\n"
#ifndef A2UI_LEGACY_QNX_DEMO_SALT
            "  --verdict-log-pending N: queued summaries (1-256, default 64)\n"
#endif
            "  --verdict-log-keep N: keep N log files incl. live (default 3)\n"
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
            "  --salt HEX16: projection-registry salt (required: no urandom here)\n"
#endif
            "  --projection-displays N: tracked displays (1-128, default 128)\n"
            "  --resmgr-transactions N: live drive transactions (1-32, default 32)\n"
            "  --admit-bind-state: also refuse expired tokens or\n"
            "                      tokens superseded by a newer issue or state\n"
            "                      revision (default: pure byte-authenticity)\n"
            "  --actions PATH: OEM action-class table (see schemas/\n"
            "                  action-classes-v1.json; bad file refuses start)\n",
            prog);
}

}  // namespace

int main(int argc, char** argv) {
#if defined(A2UI_HARDENED_PROFILE) || defined(A2UI_SECPOL)
    bool bindAdmit = true;
#else
    bool demoSnapshot = false;
    bool bindAdmit = false;
#endif
    size_t projectionDisplays = a2ui::kProjectionRegistryDisplays;
    size_t maxTransactions = a2ui::kMaxPendingTransactions;
    std::string signalPath = "/dev/a2ui_signals";
    std::string verdictPath;
    int64_t verdictMaxBytes = a2ui_qnx::VerdictLog::kDefaultMaxBytes;
    int verdictKeep = a2ui_qnx::VerdictLog::kDefaultKeepFiles;
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
    constexpr size_t verdictPending = 0;
    std::string saltHex;
#else
    size_t verdictPending = a2ui_qnx::VerdictLog::kDefaultPending;
#endif
    std::string actionsPath;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--demo-allow-client-snapshot") == 0) {
#if defined(A2UI_HARDENED_PROFILE) || defined(A2UI_SECPOL)
            fprintf(stderr, "a2uid: hardened profile refuses %s\n", argv[i]);
            return 2;
#else
            demoSnapshot = true;
#endif
        } else if (strcmp(argv[i], "--signal-dev") == 0 && i + 1 < argc) {
            signalPath = argv[++i];
        } else if (strcmp(argv[i], "--verdict-log") == 0 && i + 1 < argc) {
            verdictPath = argv[++i];
        } else if (strcmp(argv[i], "--verdict-log-max-mb") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long mb = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || mb < 1 || mb > kMaxMbFlag) {
                fprintf(stderr, "a2uid: --verdict-log-max-mb needs 1-1048576\n");
                return 2;
            }
            verdictMaxBytes = static_cast<int64_t>(mb) * 1024 * 1024;
#ifndef A2UI_LEGACY_QNX_DEMO_SALT
        } else if (strcmp(argv[i], "--verdict-log-pending") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long pending = strtol(argv[++i], &end, 10);
            if (*end != '\0' || pending < 1 ||
                pending > static_cast<long>(a2ui_qnx::VerdictLog::kMaxPending)) {
                fprintf(stderr, "a2uid: --verdict-log-pending needs 1-256\n");
                return 2;
            }
            verdictPending = static_cast<size_t>(pending);
#endif
        } else if (strcmp(argv[i], "--verdict-log-keep") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long keep = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || keep < 1 || keep > 1000) {
                fprintf(stderr, "a2uid: --verdict-log-keep needs 1-1000\n");
                return 2;
            }
            verdictKeep = static_cast<int>(keep);
        } else if (i + 1 < argc &&
                   (strcmp(argv[i], "--projection-displays") == 0 ||
                    strcmp(argv[i], "--resmgr-transactions") == 0)) {
            const char* flag = argv[i];
            char* end = nullptr;
            const long value = strtol(argv[++i], &end, 10);
            const bool displays = strcmp(flag, "--projection-displays") == 0;
            const long max = static_cast<long>(displays ? a2ui::kProjectionRegistryDisplays
                                                        : a2ui::kMaxPendingTransactions);
            if (*end != '\0' || value < 1 || value > max) {
                fprintf(stderr, "a2uid: %s needs 1-%ld\n", flag, max);
                return 2;
            }
            (displays ? projectionDisplays : maxTransactions) = static_cast<size_t>(value);
#if defined(A2UI_HARDENED_PROFILE) || defined(A2UI_SECPOL)
        } else if (strcmp(argv[i], "--salt") == 0) {
            fprintf(stderr, "a2uid: hardened profile refuses %s\n", argv[i]);
            return 2;
#elif defined(A2UI_LEGACY_QNX_DEMO_SALT)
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
#ifdef A2UI_SECPOL
    if (signalPath != "/dev/a2ui_signals" || verdictPath.empty() ||
        verdictPath.front() != '/' || getuid() == 0 || geteuid() == 0 ||
        getgid() == 0 || getegid() == 0) {
        fprintf(stderr, "a2uid: hardened profile requires non-root credentials, trusted "
                        "signals at /dev/a2ui_signals, and an absolute verdict log path\n");
        return 1;
    }
#endif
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
#if !defined(A2UI_HARDENED_PROFILE) && !defined(A2UI_SECPOL)
    if (demoSnapshot) {
        printf("a2uid: DEMO MODE: trusting client snapshots (--demo-allow-client-snapshot)\n");
        fflush(stdout);
    }
#endif
    // Static with the registries: the detached server thread reaches this log.
    static std::unique_ptr<a2ui_qnx::VerdictLog> log;
    if (!verdictPath.empty()) {
        try {
            log = std::make_unique<a2ui_qnx::VerdictLog>(verdictPath, verdictMaxBytes,
                                                         verdictKeep, verdictPending);
        } catch (const std::exception& e) {
            fprintf(stderr, "a2uid: %s\n", e.what());
            return 1;
        }
        printf("a2uid: verdict log at %s\n", verdictPath.c_str());
        fflush(stdout);
    }
    // Static: the detached server thread reaches all of these through its
    // context copy, so main's frame must not own them (see serverArgs).
    static a2ui::SignalRegistry registry;
#ifdef A2UI_LEGACY_QNX_DEMO_SALT
    // Legacy QNX demo target only: derive a 256-bit key from the 64-bit
    // demo salt so it links the same libcore_qnx.a as a2uid-hardened.
    auto deriveLegacyDemoKey = [](uint64_t s) -> a2ui::AdmissionKey {
        constexpr char kDomain[] = "a2ui.demo-salt.v2";
        uint8_t saltLe[8];
        for (size_t i = 0; i < 8; ++i) {
            saltLe[i] = static_cast<uint8_t>((s >> (i * 8)) & 0xffu);
        }
        crypto_blake2b_ctx ctx;
        crypto_blake2b_init(&ctx, a2ui::kAdmissionKeyBytes);
        crypto_blake2b_update(&ctx, reinterpret_cast<const uint8_t*>(kDomain), sizeof(kDomain) - 1);
        crypto_blake2b_update(&ctx, saltLe, sizeof(saltLe));
        a2ui::AdmissionKey derived{};
        crypto_blake2b_final(&ctx, derived.data());
        crypto_wipe(&ctx, sizeof(ctx));
        return derived;
    };
    a2ui::AdmissionKey legacyKey = deriveLegacyDemoKey(salt);
    static a2ui::ProjectionRegistry projections(legacyKey, a2ui::kProjectionRegistryCapacity,
                                                projectionDisplays);
    a2ui::wipeKey(legacyKey);
#else
    static a2ui::ProjectionRegistry projections(*key, a2ui::kProjectionRegistryCapacity,
                                                projectionDisplays);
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
#if !defined(A2UI_HARDENED_PROFILE) && !defined(A2UI_SECPOL)
    ctx.allowClientSnapshot = demoSnapshot;
#endif
    ctx.signals = &registry;
    ctx.registry = &projections;
    ctx.enforceAdmitBinding = bindAdmit;
    ctx.actionOverlay = std::move(overlay);
    ServerArgs& args = serverArgs();
    args.ctx = ctx;
    args.log = log.get();
#ifdef A2UI_SECPOL
    args.chid = a2ui_qnx::attachChannel();
    if (args.chid == -1) {
        return 1;
    }
    const int result = a2ui_qnx::runResmgrFrontend(ctx, signalPath, log.get(), maxTransactions,
                                                 [&args] {
        if (secpol_transition_type(nullptr, a2ui_qnx::kRunType, SECPOL_TYPE_NAME) != 0) {
            perror("a2uid: secpol_transition_type");
            return false;
        }
        if (!a2ui_qnx::dropPublicChannel()) {
            return false;
        }
        pthread_t channel;
        const int err = pthread_create(&channel, nullptr, channelThread, &args);
        if (err != 0) {
            fprintf(stderr, "a2uid: pthread_create(channel): %s\n", strerror(err));
            return false;
        }
        pthread_detach(channel);
        puts("a2uid: hardened dispatch ready");
        fflush(stdout);
        return true;
    });
    _Exit(result);
#else
    args.signalPath = signalPath;
    args.maxTransactions = maxTransactions;
    pthread_t resmgr;
    if (pthread_create(&resmgr, nullptr, resmgrThread, &args) != 0) {
        perror("a2uid: pthread_create(resmgr)");
        return 1;
    }
    pthread_detach(resmgr);
    const int chid = a2ui_qnx::attachChannel();
    _Exit(chid == -1 ? 1 : a2ui_qnx::runChannelServer(chid, ctx, log.get()));
#endif
}
