// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.

// a2ui-drive: the demo client. Builds the scenario surface, sends it through
// one seam, and prints the projection + verdicts in the demo transcript
// format (see demo/VIDEO-SCRIPT.md).
//
//   a2ui-drive --scenario <id> [--via channel|PATH] [--root ID]
//              [--include-snapshot --mask <hex> --trust yes|no]
//   a2ui-drive --signal --display <id> --mask <hex> --source <name>
//              [--signal-dev PATH]
//   a2ui-drive --invoke <action> [--display <id>] [--via channel|PATH]
//   Drive and invoke accept --ipc-timeout-ms <1-10000> for native probes.
//
// Drive requests carry NO vehicle state: signals post separately via
// --signal (source: delivered|disconnected|demo) to the trusted seam, and
// the transcript prints the enforced values back from the response.
// --via channel (default) uses name_open("a2ui")+MsgSend; --via /dev/a2ui
// uses one fd for write+read. --include-snapshot restores the legacy wire
// (demo-flag testing only). Demo surfaces are compiled in (see
// buildSurface); the scenario JSON files carry narration, not surfaces.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <time.h>
#include <unistd.h>

#include <iostream>
#include <string>
#include <vector>

#include "json.h"

namespace {

struct Options {
    bool signal = false;
    bool invoke = false;
    std::string invokeAction;
    std::string scenario;
    std::string display = "driver";
    int mask = 0;
    bool trustworthy = false;
    bool hasTrust = false;
    bool hasMask = false;
    std::string source;
    std::string signalDev = "/dev/a2ui_signals";
    bool includeSnapshot = false;
    std::string via = "channel";
    uint64_t ipcTimeoutNs = 0;
    std::string root;
};

bool parseHex(const std::string& text, int& out) {
    char* end = nullptr;
    long value = strtol(text.c_str(), &end, 16);
    if (end == text.c_str() || *end != '\0' || value < 0 || value > 0xffffffff) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

bool parseArgs(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto needValue = [&](const char* flag, std::string& out) {
            if (++i >= argc) {
                std::cerr << "missing value for " << flag << "\n";
                return false;
            }
            out = argv[i];
            return true;
        };
        if (arg == "--scenario") {
            std::string value;
            if (!needValue("--scenario", value)) {
                return false;
            }
            options.scenario = value;
        } else if (arg == "--mask") {
            std::string value;
            if (!needValue("--mask", value) || !parseHex(value, options.mask)) {
                std::cerr << "bad --mask (want hex like 0 or 1ff)\n";
                return false;
            }
            options.hasMask = true;
        } else if (arg == "--trust") {
            std::string value;
            if (!needValue("--trust", value)) {
                return false;
            }
            if (value != "yes" && value != "no") {
                std::cerr << "bad --trust (want yes|no)\n";
                return false;
            }
            options.trustworthy = value == "yes";
            options.hasTrust = true;
        } else if (arg == "--via") {
            if (!needValue("--via", options.via)) {
                return false;
            }
        } else if (arg == "--ipc-timeout-ms") {
            std::string value;
            if (!needValue("--ipc-timeout-ms", value)) {
                return false;
            }
            char* end = nullptr;
            const long ms = strtol(value.c_str(), &end, 10);
            if (*end != '\0' || ms < 1 || ms > 10000) {
                std::cerr << "--ipc-timeout-ms needs 1-10000\n";
                return false;
            }
            options.ipcTimeoutNs = static_cast<uint64_t>(ms) * 1000000;
        } else if (arg == "--root") {
            if (!needValue("--root", options.root)) {
                return false;
            }
        } else if (arg == "--signal") {
            options.signal = true;
        } else if (arg == "--invoke") {
            if (!needValue("--invoke", options.invokeAction)) {
                return false;
            }
            options.invoke = true;
        } else if (arg == "--display") {
            if (!needValue("--display", options.display)) {
                return false;
            }
        } else if (arg == "--source") {
            if (!needValue("--source", options.source)) {
                return false;
            }
        } else if (arg == "--signal-dev") {
            if (!needValue("--signal-dev", options.signalDev)) {
                return false;
            }
        } else if (arg == "--include-snapshot") {
            options.includeSnapshot = true;
        } else {
            std::cerr << "unknown arg: " << arg << "\n";
            return false;
        }
    }
    if (options.signal) {
        if (options.source != "delivered" && options.source != "disconnected" &&
            options.source != "demo") {
            std::cerr << "need --signal --display ID --mask HEX "
                         "--source delivered|disconnected|demo\n";
            return false;
        }
        return true;
    }
    if (options.invoke) {
        return true;
    }
    if (options.scenario.empty()) {
        std::cerr << "need --scenario ID [--via channel|PATH] [--root ID]\n";
        return false;
    }
    // --mask/--trust describe a guest snapshot, which drive requests no
    // longer carry; reject loudly rather than silently ignore.
    if ((options.hasMask || options.hasTrust) && !options.includeSnapshot) {
        std::cerr << "--mask/--trust need --signal (post a reading) or "
                     "--include-snapshot (legacy wire)\n";
        return false;
    }
    if (options.includeSnapshot && (!options.hasMask || !options.hasTrust)) {
        std::cerr << "--include-snapshot needs --mask HEX --trust yes|no\n";
        return false;
    }
    return true;
}

// The demo surfaces, keyed by scenario id. Ids are stable so decisions print
// against them.
std::vector<a2ui::Json> buildSurface(const std::string& scenario, std::string& root) {
    auto entry = [](const char* id, const char* type) {
        a2ui::Json e = a2ui::Json::object();
        e["id"] = id;
        e["component"] = type;
        return e;
    };
    if (scenario == "nyc_qnx_concierge") {
        root = "queens_run";
        a2ui::Json col = entry("queens_run", "Column");
        col["children"] = a2ui::Json::array({"route", "art", "row", "store", "clip", "search"});
        a2ui::Json route = entry("route", "Text");
        route["title"] = "Queens Center via I-495";
        route["action"] = "mute";  // tap the route banner to mute guidance audio
        a2ui::Json art = entry("art", "Image");
        art["title"] = "Store front";
        a2ui::Json row = entry("row", "Row");
        row["title"] = "Route";
        a2ui::Json store = entry("store", "Button");
        store["title"] = "Queens Center pickup";
        store["action"] = "purchase";
        a2ui::Json clip = entry("clip", "Video");
        clip["title"] = "Dart Disco NYC";
        a2ui::Json search = entry("search", "TextField");
        search["title"] = "Search";
        search["action"] = "search";
        return {col, route, art, row, store, clip, search};
    }
    std::cerr << "unknown scenario: " << scenario << "\n";
    exit(2);
}

std::string maskName(int mask, bool trustworthy) {
    if (!trustworthy) {
        return "UNTRUSTED";
    }
    if (mask == 0x0) {
        return "BASELINE";
    }
    if ((mask & 0x1ff) == 0x1ff) {
        return "FULLY_RESTRICTED";
    }
    return "RESTRICTED";
}

std::string reasonFor(const std::string& verdict, const std::string& cls, const std::string& action,
                      bool trustworthy, bool videoPruned) {
    if (verdict == "CONFIRM") {
        return "(" + cls + ", parked: ask the driver)";
    }
    if (verdict == "REFUSE") {
        if (!trustworthy) {
            return "(fail-closed: untrusted reading)";
        }
        return "(no confirmation at speed: a dialog doubles the glances)";
    }
    if (action == "mute" && videoPruned) {
        return "(SAFE: the video yields to audio, which is not visual)";
    }
    return "(" + cls + ")";
}

void printTranscript(const a2ui::Json& request, const a2ui::Json& response) {
    std::cout << "surface: " << request["root"].get<std::string>() << " (";
    bool first = true;
    for (const a2ui::Json& comp : request["components"]) {
        if (comp["id"].get<std::string>() == request["root"].get<std::string>()) {
            continue;  // root listed by name above; show its children
        }
        if (!first) {
            std::cout << ", ";
        }
        first = false;
        std::cout << comp["component"].get<std::string>();
    }
    std::cout << ")\n";

    if (response.contains("error")) {
        std::cout << "error: " << response["error"]["category"].get<std::string>() << ": "
                  << response["error"]["message"].get<std::string>() << "\n";
        return;
    }
    // The enforced values, echoed back — never what the client asserted.
    int mask = response["mask"].get<int>();
    bool trustworthy = response["trustworthy"].get<bool>();
    std::cout << "mask=0x" << std::hex << mask << std::dec << " " << maskName(mask, trustworthy);
    if (trustworthy) {
        std::cout << " trusted";
    } else {
        std::cout << " (fail-closed)";
    }
    std::cout << "\n";
    const a2ui::Json& projection = response["projection"];
    const a2ui::Json& decisions = response["decisions"];
    const a2ui::Json& classes = response["classes"];
    if (projection.is_null()) {
        std::cout << "projection: nothing survives\n";
    } else {
        std::cout << "projection: ";
        bool firstChild = true;
        for (const a2ui::Json& child : projection["children"]) {
            if (!firstChild) {
                std::cout << ", ";
            }
            firstChild = false;
            std::cout << child["type"].get<std::string>();
        }
        std::cout << "\n";
    }
    if (!response["removed"].empty()) {
        std::cout << "  pruned:";
        for (const a2ui::Json& entry : response["removed"]) {
            std::cout << " " << entry["type"].get<std::string>();
        }
        std::cout << "\n";
    }
    bool videoPruned = false;
    for (const a2ui::Json& entry : response["removed"]) {
        videoPruned = videoPruned || entry["type"].get<std::string>() == "Video";
    }
    // Surface order (insertion), not id order, so the tape reads top-down.
    for (const a2ui::Json& comp : request["components"]) {
        std::string id = comp["id"].get<std::string>();
        if (!comp.contains("action") || !decisions.contains(id)) {
            continue;
        }
        std::cout << "  " << comp["action"].get<std::string>() << " -> "
                  << decisions[id].get<std::string>() << " "
                  << reasonFor(decisions[id].get<std::string>(), classes[id].get<std::string>(),
                               comp["action"].get<std::string>(), trustworthy, videoPruned)
                  << "\n";
    }
}

[[noreturn]] void ipcFailure(const char* operation) {
    const int error = errno;
    std::cerr << operation << " failed: " << strerror(error) << "\n";
    exit(error == ETIMEDOUT ? 3 : 1);
}

void armIpcTimeout(uint64_t timeoutNs) {
    if (timeoutNs != 0 &&
        TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                     nullptr, &timeoutNs, nullptr) == -1) {
        std::cerr << "TimerTimeout failed: " << strerror(errno) << "\n";
        exit(1);
    }
}

std::string sendViaChannel(const std::string& request, uint64_t timeoutNs) {
    // Retry: at boot the drive can start before a2uid registers its name.
    int coid = -1;
    const int attempts = timeoutNs == 0 ? 5 : 1;
    for (int attempt = 0; attempt < attempts && coid == -1; ++attempt) {
        armIpcTimeout(timeoutNs);
        coid = name_open("a2ui", 0);
        if (coid == -1 && timeoutNs == 0) {
            sleep(1);
        }
    }
    if (coid == -1) {
        ipcFailure("name_open(a2ui)");
    }
    std::string reply(256 * 1024, '\0');
    armIpcTimeout(timeoutNs);
    const int status = MsgSend(coid, request.data(), request.size(), &reply[0], reply.size());
    if (status == -1) {
        ipcFailure("MsgSend");
    }
    armIpcTimeout(timeoutNs);
    name_close(coid);
    // MsgSend returns the status, not a length; the server NUL-terminates.
    return std::string(reply.c_str());
}

std::string sendViaResmgr(const std::string& path, const std::string& request,
                          uint64_t timeoutNs) {
    armIpcTimeout(timeoutNs);
    int fd = open(path.c_str(), O_RDWR);
    if (fd == -1) {
        ipcFailure(("open(" + path + ")").c_str());
    }
    const char* cursor = request.data();
    std::size_t left = request.size();
    while (left > 0) {
        armIpcTimeout(timeoutNs);
        ssize_t wrote = write(fd, cursor, left);
        if (wrote <= 0) {
            if (wrote == 0) {
                errno = EIO;
            }
            ipcFailure("write");
        }
        cursor += wrote;
        left -= static_cast<std::size_t>(wrote);
    }
    std::string reply;
    char buffer[65536];
    for (;;) {
        armIpcTimeout(timeoutNs);
        ssize_t got = read(fd, buffer, sizeof(buffer));
        if (got < 0) {
            ipcFailure("read");
        }
        if (got == 0) {
            break;
        }
        reply.append(buffer, static_cast<std::size_t>(got));
    }
    armIpcTimeout(timeoutNs);
    close(fd);
    return reply;
}

}  // namespace

int postSignal(const Options& options) {
    if (!options.hasMask) {
        std::cerr << "--signal needs --mask HEX\n";
        return 2;
    }
    a2ui::Json update = a2ui::Json::object();
    update["display"] = options.display;
    update["mask"] = options.mask;
    update["source"] = options.source;
    std::string text = update.dump();
    int fd = open(options.signalDev.c_str(), O_WRONLY);
    if (fd == -1) {
        std::cerr << "signal open " << options.signalDev << " failed: " << strerror(errno)
                  << "\n";
        return 1;
    }
    ssize_t written = write(fd, text.data(), text.size());
    close(fd);
    if (written != static_cast<ssize_t>(text.size())) {
        std::cerr << "signal write failed: " << strerror(errno) << "\n";
        return 1;
    }
    return 0;
}

int runInvoke(const Options& options) {
    a2ui::Json wire = a2ui::Json::object();
    wire["op"] = "invoke";
    wire["action"] = options.invokeAction;
    wire["display"] = options.display;
    std::string text = wire.dump();
    std::string reply = options.via == "channel" ? sendViaChannel(text, options.ipcTimeoutNs)
        : sendViaResmgr(options.via, text, options.ipcTimeoutNs);
    a2ui::Json response = a2ui::Json::parse(reply);
    if (response.contains("error")) {
        std::cout << "error: " << response["error"]["category"].get<std::string>() << ": "
                  << response["error"]["message"].get<std::string>() << "\n";
        return 1;
    }
    std::cout << options.invokeAction << " -> "
              << response["decision"].get<std::string>() << " ("
              << response["class"].get<std::string>() << ")\n";
    return 0;
}

int main(int argc, char** argv) {
    Options options;
    if (!parseArgs(argc, argv, options)) {
        return 2;
    }
    if (options.signal) {
        return postSignal(options);
    }
    if (options.invoke) {
        return runInvoke(options);
    }
    std::string root;
    std::vector<a2ui::Json> components = buildSurface(options.scenario, root);
    if (!options.root.empty()) {
        root = options.root;
    }

    a2ui::Json wire = a2ui::Json::object();
    wire["surfaceId"] = "s";
    wire["version"] = "1.0";
    wire["catalogId"] = "automotive";
    wire["components"] = components;
    wire["root"] = root;
    wire["display"] = options.display;
    if (options.includeSnapshot) {
        a2ui::Json snapshot = a2ui::Json::object();
        snapshot["display"] = options.display;
        snapshot["mask"] = options.mask;
        snapshot["trustworthy"] = options.trustworthy;
        wire["snapshot"] = snapshot;
    }

    std::string text = wire.dump();
    std::string reply = options.via == "channel" ? sendViaChannel(text, options.ipcTimeoutNs)
        : sendViaResmgr(options.via, text, options.ipcTimeoutNs);
    printTranscript(wire, a2ui::Json::parse(reply));
    return 0;
}
