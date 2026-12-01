// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "can_map.h"

#include <errno.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "bridge_util.h"

// can_bridge: SocketCAN bring-up adapter. Reads frames from a CAN interface,
// evaluates the rule file (see can_map.h), and posts registry updates on
// CHANGE only (a 100 Hz frame must not become 100 posts/sec), plus a
// periodic refresh (--refresh-ms, default 5 s) so a daemon restart recovers
// without waiting for the next bus change. Bring-up scaffold: programs
// replace the rule table with their DBC-derived mapping; the socket loop,
// change suppression, and kernel filter stay.
//
//   can_bridge --can vcan0 --rules rules.json --signal-dev /tmp/sig.sock
namespace {

void usage(const char* prog) {
    fprintf(stderr,
            "usage: %s --can IFACE --rules PATH --signal-dev PATH [--refresh-ms N]\n"
            "  --can IFACE: SocketCAN interface (vcan0 for bring-up)\n"
            "  --rules PATH: rule-table JSON (see ports/adapters/can_map.h)\n"
            "  --signal-dev PATH: signal intake socket\n"
            "  --refresh-ms N: re-post live readings every N ms (default 5000, 0 disables)\n",
            prog);
}

bool readFile(const std::string& path, std::string& out) {
    std::ifstream file(path);
    if (!file) {
        return false;
    }
    std::ostringstream text;
    text << file.rdbuf();
    out = text.str();
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    std::string iface, rulesPath, signalPath;
    int refreshMs = 5000;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--can") == 0 && i + 1 < argc) {
            iface = argv[++i];
        } else if (strcmp(argv[i], "--rules") == 0 && i + 1 < argc) {
            rulesPath = argv[++i];
        } else if (strcmp(argv[i], "--signal-dev") == 0 && i + 1 < argc) {
            signalPath = argv[++i];
        } else if (strcmp(argv[i], "--refresh-ms") == 0 && i + 1 < argc) {
            char* end = nullptr;
            long value = strtol(argv[++i], &end, 10);
            if (end == nullptr || *end != '\0' || value < 0 || value > 3600000) {
                fprintf(stderr, "can_bridge: --refresh-ms must be 0-3600000\n");
                return 2;
            }
            refreshMs = static_cast<int>(value);
        } else {
            usage(argv[0]);
            return 2;
        }
    }
    if (iface.empty() || rulesPath.empty() || signalPath.empty()) {
        usage(argv[0]);
        return 2;
    }
    std::string rulesText;
    if (!readFile(rulesPath, rulesText)) {
        fprintf(stderr, "can_bridge: cannot read %s\n", rulesPath.c_str());
        return 1;
    }
    std::vector<a2ui::ports::CanRule> rules;
    if (!a2ui::ports::parseCanRules(rulesText, rules)) {
        fprintf(stderr, "can_bridge: malformed rules in %s\n", rulesPath.c_str());
        return 1;
    }
    int fd = socket(PF_CAN, SOCK_RAW, CAN_RAW);
    if (fd < 0) {
        perror("can_bridge: socket(PF_CAN)");
        return 1;
    }
    ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    if (iface.size() >= sizeof(ifr.ifr_name)) {
        fprintf(stderr, "can_bridge: interface name too long\n");
        close(fd);
        return 1;
    }
    memcpy(ifr.ifr_name, iface.c_str(), iface.size() + 1);  // length proven above
    if (ioctl(fd, SIOCGIFINDEX, &ifr) != 0) {
        perror("can_bridge: SIOCGIFINDEX");
        close(fd);
        return 1;
    }
    sockaddr_can addr;
    memset(&addr, 0, sizeof(addr));
    addr.can_family = AF_CAN;
    addr.can_ifindex = ifr.ifr_ifindex;
    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        perror("can_bridge: bind");
        close(fd);
        return 1;
    }
    // Kernel-side filter from the rule ids: don't wake on unrelated 100 Hz
    // bus traffic. Extended rules match with the EFF flag bit included.
    static_assert(a2ui::ports::kCanEffFlag == CAN_EFF_FLAG, "can_map mirrors linux/can.h");
    static_assert(a2ui::ports::kCanEffMask == CAN_EFF_MASK, "can_map mirrors linux/can.h");
    static_assert(a2ui::ports::kCanSffMask == CAN_SFF_MASK, "can_map mirrors linux/can.h");
    std::vector<can_filter> filters;
    for (const auto& [id, mask] : a2ui::ports::canFilterSpecs(rules)) {
        filters.push_back(can_filter{id, mask});
    }
    // Installed unconditionally: with empty rules the zero-length filter
    // drops every frame in kernel space (verified on 6.8: NULL/0 receives
    // nothing, while no filter at all would wake userland on all traffic).
    if (setsockopt(fd, SOL_CAN_RAW, CAN_RAW_FILTER,
                   filters.empty() ? nullptr : filters.data(),
                   static_cast<socklen_t>(filters.size() * sizeof(can_filter))) != 0) {
        perror("can_bridge: CAN_RAW_FILTER");
        close(fd);
        return 1;
    }
    printf("can_bridge: %s -> %s (%zu rules)\n", iface.c_str(), signalPath.c_str(),
           rules.size());
    fflush(stdout);
    // 100 ms bound: a wedged intake stalls one poll iteration, not the bus.
    auto postLive = [&](const std::string& display, int mask) {
        if (a2ui::ports::postReading(signalPath, display, mask, "delivered",
                                     /*timeoutMs=*/100) != "ok\n") {
            fprintf(stderr, "can_bridge: intake nacked %s mask %d\n", display.c_str(), mask);
            return false;
        }
        return true;
    };
    std::map<std::string, int> lastMask;
    pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    can_frame frame;
    for (;;) {
        pfd.revents = 0;
        int ready = poll(&pfd, 1, refreshMs > 0 ? refreshMs : -1);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("can_bridge: poll");
            close(fd);
            return 1;
        }
        if (ready == 0) {
            // Refresh tick: re-post live readings (daemon-restart recovery).
            for (const auto& [display, mask] : lastMask) {
                postLive(display, mask);
            }
            continue;
        }
        ssize_t count = read(fd, &frame, sizeof(frame));
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("can_bridge: read");
            close(fd);
            return 1;
        }
        if (static_cast<std::size_t>(count) < sizeof(can_frame)) {
            continue;  // short read: never a valid frame
        }
        std::string display;
        int mask = 0;
        if (!a2ui::ports::evalCanFrame(rules, frame.can_id, frame.data, frame.can_dlc,
                                       display, mask)) {
            continue;  // no rule matched: not our signal
        }
        auto known = lastMask.find(display);
        if (known != lastMask.end() && known->second == mask) {
            continue;  // unchanged: suppress the post
        }
        if (postLive(display, mask)) {
            lastMask[display] = mask;
        }
    }
    return 0;
}
