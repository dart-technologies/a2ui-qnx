// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "runtime_key.h"
#include "signal_intake.h"
#include "tcp_server.h"
#include "uds_server.h"

#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <chrono>
#include <cstddef>
#include <future>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>

#include "bounded_json.h"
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
            "[--demo-allow-client-snapshot] [--demo-tcp PORT]\n"
            "  --socket PATH: drive seam (default /tmp/a2ui.sock)\n"
            "  --signal-dev PATH: trusted signal intake (default /tmp/a2ui_signals.sock)\n"
            "  --verdict-log PATH: append one JSONL audit line per transaction\n"
            "  --verdict-log-max-mb N: rotate each N MiB (default 8)\n"
            "  --verdict-log-pending N: queued summaries (1-256, default 64)\n"
            "  --verdict-log-keep N: keep N log files incl. live (default 3)\n"
            "  --demo-allow-client-snapshot: accept guest-supplied snapshots (demo only)\n"
            "  --demo-tcp PORT: also serve framed drive on 127.0.0.1:PORT (demo only)\n"
            "  --projection-displays N: tracked displays (1-128, default 128)\n"
            "  --connections N: live connections (1-32, default 32)\n"
            "  --connections-per-uid N: UDS connections per Linux UID (1-32, default 4)\n"
            "  --guest-socket PATH --guest-gid N: separate Linux guest listener and group\n"
            "  --protected-display NAME: reserve issuance for the private listener (default driver)\n"
            "  --frame-timeout-ms N: deadline per header/body/write (1-10000, default 2000)\n"
            "  --admit-bind-state: also refuse expired tokens or\n"
            "                      tokens superseded by a newer issue or state\n"
            "                      revision (default: pure byte-authenticity)\n"
            "  --actions PATH: OEM action-class table (see schemas/\n"
            "                  action-classes-v1.json; bad file refuses start)\n",
            prog);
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

}  // namespace

int main(int argc, char** argv) {
    // A client disconnecting mid-reply must break the connection, not the
    // daemon: writes to dead sockets fail EPIPE instead of raising SIGPIPE.
    signal(SIGPIPE, SIG_IGN);
    umask(0077);
#ifdef A2UI_HARDENED_PROFILE
    bool bindAdmit = true;
#else
    bool demoSnapshot = false;
    int demoTcpPort = 0;
    bool bindAdmit = false;
#endif
    size_t projectionDisplays = a2ui::kProjectionRegistryDisplays;
    a2ui::ports::ConnectionLimits connections;
    std::string socketPath = "/tmp/a2ui.sock";
    std::string guestSocket;
    std::optional<gid_t> guestGroup;
    std::string protectedDisplay = "driver";
    std::string signalPath = "/tmp/a2ui_signals.sock";
    std::string verdictPath;
    int64_t verdictMaxBytes = a2ui_qnx::VerdictLog::kDefaultMaxBytes;
    int verdictKeep = a2ui_qnx::VerdictLog::kDefaultKeepFiles;
    size_t verdictPending = a2ui_qnx::VerdictLog::kDefaultPending;
    std::string actionsPath;
    for (int i = 1; i < argc; ++i) {
#ifdef A2UI_HARDENED_PROFILE
        if (strcmp(argv[i], "--demo-allow-client-snapshot") == 0 ||
            strcmp(argv[i], "--demo-tcp") == 0) {
            fprintf(stderr, "a2uid: hardened profile refuses %s\n", argv[i]);
            return 2;
        }
#else
        if (strcmp(argv[i], "--demo-allow-client-snapshot") == 0) {
            demoSnapshot = true;
            continue;
        }
#endif
        if (strcmp(argv[i], "--socket") == 0 && i + 1 < argc) {
            socketPath = argv[++i];
        } else if (strcmp(argv[i], "--guest-socket") == 0 && i + 1 < argc) {
            guestSocket = argv[++i];
        } else if (strcmp(argv[i], "--guest-gid") == 0 && i + 1 < argc) {
            const char* text = argv[++i];
            char* end = nullptr;
            const unsigned long value = strtoul(text, &end, 10);
            if (text == end || *end != '\0' || value >= std::numeric_limits<gid_t>::max()) {
                fprintf(stderr, "a2uid: invalid guest group\n");
                return 2;
            }
            guestGroup = static_cast<gid_t>(value);
        } else if (strcmp(argv[i], "--protected-display") == 0 && i + 1 < argc) {
            protectedDisplay = argv[++i];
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
        } else if (strcmp(argv[i], "--verdict-log-pending") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long pending = strtol(argv[++i], &end, 10);
            if (*end != '\0' || pending < 1 ||
                pending > static_cast<long>(a2ui_qnx::VerdictLog::kMaxPending)) {
                fprintf(stderr, "a2uid: --verdict-log-pending needs 1-256\n");
                return 2;
            }
            verdictPending = static_cast<size_t>(pending);
        } else if (strcmp(argv[i], "--verdict-log-keep") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long keep = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || keep < 1 || keep > 1000) {
                fprintf(stderr, "a2uid: --verdict-log-keep needs 1-1000\n");
                return 2;
            }
            verdictKeep = static_cast<int>(keep);
#ifndef A2UI_HARDENED_PROFILE
        } else if (strcmp(argv[i], "--demo-tcp") == 0 && i + 1 < argc) {
            // Strict: atoi("abc") == 0 would silently disable the seam.
            char* end = nullptr;
            long port = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || port <= 0 || port > 65535) {
                fprintf(stderr, "a2uid: --demo-tcp needs a port 1-65535\n");
                return 2;
            }
            demoTcpPort = static_cast<int>(port);
#endif
        } else if (i + 1 < argc &&
                   (strcmp(argv[i], "--projection-displays") == 0 ||
                    strcmp(argv[i], "--connections") == 0 ||
                    strcmp(argv[i], "--connections-per-uid") == 0 ||
                    strcmp(argv[i], "--frame-timeout-ms") == 0)) {
            const char* flag = argv[i];
            char* end = nullptr;
            const long value = strtol(argv[++i], &end, 10);
            const bool displays = strcmp(flag, "--projection-displays") == 0;
            const bool timeout = strcmp(flag, "--frame-timeout-ms") == 0;
            const long max = displays ? static_cast<long>(a2ui::kProjectionRegistryDisplays)
                                      : timeout ? 10000L : 32L;
            if (*end != '\0' || value < 1 || value > max) {
                fprintf(stderr, "a2uid: %s needs 1-%ld\n", flag, max);
                return 2;
            }
            if (displays) {
                projectionDisplays = static_cast<size_t>(value);
            } else if (timeout) {
                connections.frameTimeoutMs = static_cast<int>(value);
            } else if (strcmp(flag, "--connections") == 0) {
                connections.total = static_cast<int>(value);
            } else {
                connections.perUid = static_cast<int>(value);
            }
        } else if (strcmp(argv[i], "--admit-bind-state") == 0) {
            bindAdmit = true;
        } else if (strcmp(argv[i], "--actions") == 0 && i + 1 < argc) {
            actionsPath = argv[++i];
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    connections.reservePriority = !guestSocket.empty();
    if (connections.reservePriority != guestGroup.has_value() ||
        (connections.reservePriority &&
         (connections.total < 4 ||
#ifndef A2UI_HARDENED_PROFILE
          demoTcpPort != 0 || demoSnapshot ||
#endif
          guestSocket == socketPath || guestSocket == signalPath || socketPath == signalPath ||
          protectedDisplay.empty() ||
          protectedDisplay.size() > a2ui::JsonLimits{}.maxStringBytes))) {
        fprintf(stderr, "a2uid: guest isolation needs distinct paths, a group, a display, "
                        "at least four slots, and no demo modes\n");
        return 2;
    }
#ifndef __linux__
    if (connections.reservePriority) {
        fprintf(stderr, "a2uid: guest isolation requires Linux peer credentials\n");
        return 2;
    }
#endif
#ifndef A2UI_HARDENED_PROFILE
    if (demoTcpPort != 0 && connections.total < 4) {
        fprintf(stderr, "a2uid: --demo-tcp requires at least four connection slots\n");
        return 2;
    }
#endif
    const auto key = a2ui::RuntimeKey::generate();
    if (!key) {
        fprintf(stderr, "a2uid: trusted runtime key unavailable; refusing to start\n");
        return 1;
    }
#ifndef A2UI_HARDENED_PROFILE
    if (demoSnapshot) {
        printf("a2uid: DEMO MODE: trusting client snapshots (--demo-allow-client-snapshot)\n");
        fflush(stdout);
    }
#endif
    std::unique_ptr<a2ui_qnx::VerdictLog> log;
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
    a2ui::SignalRegistry registry;
    a2ui::ProjectionRegistry projections(*key, a2ui::kProjectionRegistryCapacity,
                                         projectionDisplays);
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
#ifndef A2UI_HARDENED_PROFILE
    ctx.allowClientSnapshot = demoSnapshot;
#endif
    ctx.signals = &registry;
    ctx.registry = &projections;
    ctx.enforceAdmitBinding = bindAdmit;
    ctx.actionOverlay = std::move(overlay);
    a2ui::ports::AuditSink audit;
    if (log) {
        a2ui_qnx::VerdictLog* raw = log.get();
        audit = [raw](const std::string& request, const std::string& reply) {
            raw->append(request, reply);
        };
    }
    // Bind-readiness handoff: a thread that fails to bind must fail the
    // daemon at startup, not run half-dead in the background.
    auto awaitReady = [](std::future<bool>& ready, const char* what) {
        if (ready.wait_for(std::chrono::seconds(5)) != std::future_status::ready) {
            fprintf(stderr, "a2uid: %s did not report readiness; refusing to start\n", what);
            return false;
        }
        try {
            if (!ready.get()) {
                fprintf(stderr, "a2uid: %s failed to bind; refusing to start\n", what);
                return false;
            }
        } catch (const std::exception&) {
            fprintf(stderr, "a2uid: %s failed to bind; refusing to start\n", what);
            return false;
        }
        return true;
    };
    std::promise<bool> intakeReady;
    std::future<bool> intakeFuture = intakeReady.get_future();
    std::thread intake(a2ui::ports::runSignalIntake, &registry, signalPath, std::move(intakeReady));
    intake.detach();
    if (!awaitReady(intakeFuture, "signal intake")) {
        _Exit(1);
    }
    if (connections.reservePriority) {
        ctx.protectedDisplay = protectedDisplay;
        ctx.canIssueProtectedDisplay = true;
        auto guestCtx = ctx;
        guestCtx.canIssueProtectedDisplay = false;
        std::promise<bool> guestReady;
        auto guestFuture = guestReady.get_future();
        std::thread guest(a2ui::ports::runUdsServer, guestCtx, guestSocket, audit,
                          std::move(guestReady), connections,
                          a2ui::ports::UdsAccess{guestGroup, false});
        guest.detach();
        if (!awaitReady(guestFuture, "guest seam")) {
            _Exit(1);
        }
    }
#ifndef A2UI_HARDENED_PROFILE
    if (demoTcpPort != 0) {
        printf("a2uid: DEMO MODE: TCP seam on 127.0.0.1:%d (--demo-tcp)\n", demoTcpPort);
        fflush(stdout);
        std::promise<bool> tcpReady;
        std::future<bool> tcpFuture = tcpReady.get_future();
        std::thread tcp(a2ui::ports::runTcpServer, ctx, demoTcpPort, audit, std::move(tcpReady),
                        connections);
        tcp.detach();
        if (!awaitReady(tcpFuture, "TCP seam")) {
            _Exit(1);
        }
    }
#endif
    _Exit(a2ui::ports::runUdsServer(ctx, socketPath, audit, {}, connections,
                                   {std::nullopt, connections.reservePriority}));
}
