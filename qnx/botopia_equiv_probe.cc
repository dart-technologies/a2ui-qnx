// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <termios.h>
#include <unistd.h>

#include <iostream>
#include <stdexcept>
#include <string>

#include "json.h"
#include "transaction_server.h"

namespace {

void check(bool ok, const char* operation) {
    if (!ok) {
        throw std::runtime_error(std::string(operation) + ": " + strerror(errno));
    }
}

std::string channel(const std::string& payload) {
    int coid = name_open("a2ui", 0);
    check(coid != -1, "name_open");
    std::string reply(a2ui::kMaxReplyBytes, '\0');
    int status = MsgSend(coid, payload.data(), payload.size(), reply.data(), reply.size());
    int sendError = errno;
    name_close(coid);
    errno = sendError;
    check(status == EOK, "MsgSend");
    return reply.substr(0, reply.find('\0'));
}

std::string device(const std::string& payload, bool signal, bool readReply) {
    int fd = open(signal ? "/dev/a2ui_signals" : "/dev/a2ui", readReply ? O_RDWR : O_WRONLY);
    check(fd >= 0, "open");
    try {
        ssize_t written = write(fd, payload.data(), payload.size());
        check(written >= 0, "write");
        if (static_cast<std::size_t>(written) != payload.size()) {
            throw std::runtime_error("short device write");
        }
        std::string reply;
        if (readReply) {
            char chunk[4096];
            for (;;) {
                ssize_t count = read(fd, chunk, sizeof(chunk));
                check(count >= 0, "read");
                if (count == 0) {
                    break;
                }
                reply.append(chunk, static_cast<std::size_t>(count));
                if (reply.size() > a2ui::kMaxReplyBytes) {
                    throw std::runtime_error("oversize device reply");
                }
            }
        }
        close(fd);
        return readReply ? reply : "ok\n";
    } catch (...) {
        close(fd);
        throw;
    }
}

void run() {
    termios mode{};
    check(tcgetattr(STDIN_FILENO, &mode) == 0, "tcgetattr");
    cfmakeraw(&mode);
    check(tcsetattr(STDIN_FILENO, TCSANOW, &mode) == 0, "tcsetattr");
    std::cout << "\nEQUIV_READY" << std::endl;
    for (std::string line; std::getline(std::cin, line);) {
        const auto command = a2ui::Json::parse(line);
        const auto seam = command.at("seam").get<std::string>();
        const auto payload = command.at("payload").get<std::string>();
        const bool signal = command.at("signal").get<bool>();
        if (seam != "channel" && seam != "resmgr") {
            throw std::runtime_error("unknown QNX seam");
        }
        const auto op = signal ? a2ui::Json::parse(payload).value("op", "") : "";
        const bool readReply = !signal || op == "voice-invoke" || op == "voice-execute";
        const auto reply = signal || seam == "resmgr" ? device(payload, signal, readReply)
                                                      : channel(payload);
        const a2ui::Json record = {
            {"case", command.at("case")}, {"seam", seam}, {"reply", reply}};
        std::cout << "EQUIV_RECORD " << record.dump() << std::endl;
    }
}

}  // namespace

int main() {
    try {
        run();
    } catch (const std::exception& error) {
        std::cout << "\nEQUIV_ERROR " << error.what() << std::endl;
        return 1;
    }
    return 0;
}
