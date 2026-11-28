// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "can_map.h"

#include <errno.h>
#include <linux/can.h>
#include <linux/can/raw.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "signal_post.h"

// can_bridge: SocketCAN bring-up adapter. Reads frames from a CAN interface,
// evaluates the rule file (see can_map.h), and posts registry updates on
// CHANGE only (a 100 Hz frame must not become 100 posts/sec). Bring-up
// scaffold: programs replace the rule table with their DBC-derived mapping;
// the socket loop and change suppression stay.
//
//   can_bridge --can vcan0 --rules rules.json --signal-dev /tmp/sig.sock
namespace {

void usage(const char* prog) {
    fprintf(stderr,
            "usage: %s --can IFACE --rules PATH --signal-dev PATH\n"
            "  --can IFACE: SocketCAN interface (vcan0 for bring-up)\n"
            "  --rules PATH: rule-table JSON (see ports/adapters/can_map.h)\n"
            "  --signal-dev PATH: signal intake socket\n",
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
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--can") == 0 && i + 1 < argc) {
            iface = argv[++i];
        } else if (strcmp(argv[i], "--rules") == 0 && i + 1 < argc) {
            rulesPath = argv[++i];
        } else if (strcmp(argv[i], "--signal-dev") == 0 && i + 1 < argc) {
            signalPath = argv[++i];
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
    strcpy(ifr.ifr_name, iface.c_str());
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
    printf("can_bridge: %s -> %s (%zu rules)\n", iface.c_str(), signalPath.c_str(),
           rules.size());
    fflush(stdout);
    std::map<std::string, int> lastMask;
    can_frame frame;
    for (;;) {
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
        char update[256];
        snprintf(update, sizeof(update),
                 R"({"display":"%s","mask":%d,"source":"delivered"})", display.c_str(), mask);
        std::string ack = a2ui::ports::postSignalUpdate(signalPath, update);
        if (ack != "ok\n") {
            fprintf(stderr, "can_bridge: intake nacked %s mask %d\n", display.c_str(), mask);
            continue;  // keep bridging; the registry keeps its last reading
        }
        lastMask[display] = mask;
    }
    return 0;
}
