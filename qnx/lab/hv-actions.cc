#include <fcntl.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <unistd.h>

#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

using Json = nlohmann::json;

static Json call(bool channel, const char* path, const Json& request) {
    const auto wire = request.dump();
    std::string response(256 * 1024, '\0');
    if (channel) {
        int coid = name_open("a2ui", 0);
        if (coid < 0 || MsgSend(coid, wire.data(), wire.size(), response.data(), response.size()) < 0)
            throw std::runtime_error("channel IPC");
        name_close(coid);
    } else {
        int fd = open(path, O_RDWR);
        if (fd < 0 || write(fd, wire.data(), wire.size()) != static_cast<ssize_t>(wire.size()))
            throw std::runtime_error(std::string("open/write ") + path);
        const auto n = read(fd, response.data(), response.size());
        close(fd);
        if (n <= 0) throw std::runtime_error(std::string("read ") + path);
        response.resize(n);
    }
    return Json::parse(response.c_str());
}

static Json issue(bool channel, const std::string& display, const char* action, const char* decision) {
    const auto reply = call(channel, "/dev/a2ui", {{"op", "invoke"}, {"display", display}, {"action", action}});
    if (reply.at("decision") != decision) throw std::runtime_error("unexpected invoke decision");
    auto token = reply.at("actionToken");
    if (token.at("v") != 2 || token.at("tag").get<std::string>().size() != 64)
        throw std::runtime_error("unexpected action token format");
    return token;
}

static void expect(bool channel, const std::string& display, const char* action, const Json& token,
                   const char* expected) {
    const auto reply = call(channel, "/dev/a2ui", {{"op", "execute"}, {"display", display},
                                                  {"action", action}, {"actionToken", token}});
    std::printf("route=%s display=%s action=%s execute=%s expected=%s\n",
                channel ? "channel" : "resmgr", display.c_str(), action,
                reply.dump().c_str(), expected);
    if (reply.at("execute") != expected) throw std::runtime_error("unexpected execute result");
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    try {
        const std::string mode = argv[1];
        if (mode == "signal") {
            const auto result = call(false, "/dev/a2ui_signals", {{"display", "driver"}, {"mask", 0},
                                                                 {"source", "delivered"}});
            std::printf("signal uid=%d reply=%s\n", getuid(), result.dump().c_str());
            return result.contains("error") ? 1 : 0;
        }
        if (mode != "channel" && mode != "resmgr") return 2;
        const bool channel = mode == "channel";
        std::printf("route=%s uid=%d gid=%d\n", argv[1], getuid(), getgid());
        const auto confirm = issue(channel, "driver", "purchase", "CONFIRM");
        std::printf("route=%s purchase invoke=CONFIRM, v2 action token issued\n", argv[1]);
        expect(channel, "driver", "purchase", confirm, "confirmation-required");
        expect(channel, "driver", "purchase", confirm, "confirmation-required");

        constexpr int cap = 64;
        std::vector<Json> tokens;
        for (int i = 0; i <= cap; ++i) {
            tokens.push_back(issue(channel, "driver", "dismiss", "ALLOW"));
        }
        std::printf("route=%s issued=%zu tokens on trusted parked display, expected FIFO capacity=%d\n",
                    argv[1], tokens.size(), cap);
        expect(channel, "driver", "dismiss", tokens.front(), "unsigned-action");
        expect(channel, "driver", "dismiss", tokens[1], "allow");
        expect(channel, "driver", "dismiss", tokens.back(), "allow");
        expect(channel, "driver", "dismiss", tokens.back(), "duplicate-action");
        std::printf("route=%s W1 action checks PASS\n", argv[1]);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "W1 action checks FAIL: %s (errno=%d)\n", error.what(), errno);
        return 1;
    }
}
