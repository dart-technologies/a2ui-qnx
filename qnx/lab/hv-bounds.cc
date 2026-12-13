#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <string>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/resource.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include "nlohmann/json.hpp"

using Clock = std::chrono::steady_clock;
using Json = nlohmann::ordered_json;

static void require(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL uid=%d %s errno=%d\n", getuid(), what, errno);
        std::exit(1);
    }
}

static long elapsed(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count();
}

static void arm() {
    uint64_t ns = 5000000000;
    require(TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                         nullptr, &ns, nullptr) == 0, "arm fixture IPC timeout");
}

static std::string payload(bool large, int children = 350) {
    std::string req = R"({"surfaceId":"s","version":"1.0","catalogId":"automotive","components":[{"id":"root","component":"Column","children":[)";
    if (large) {
        for (int i = 0; i < children; ++i)
            req += (i ? ",\"t" : "\"t") + std::to_string(i) + '"';
    }
    req += "]}";
    if (large) {
        for (int i = 0; i < children; ++i)
            req += ",{\"id\":\"t" + std::to_string(i) +
                   "\",\"component\":\"Text\",\"title\":{\"path\":\"/text\"}}";
    }
    req += R"(],"root":"root","display":"driver")";
    if (large) req += ",\"dataModel\":{\"text\":\"" + std::string(655, 'x') + "\"}";
    req += '}';
    if (large) req.resize(64 * 1024, ' ');
    return req;
}

static void mark(const std::string& file) {
    const int fd = open(file.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
    require(fd >= 0 && close(fd) == 0, "fixture marker");
}

static void waitFor(const std::string& file) {
    const auto end = Clock::now() + std::chrono::seconds(45);
    while (access(file.c_str(), F_OK) != 0) {
        require(Clock::now() < end, "fixture marker timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

static int proposal() {
    arm();
    const int fd = open("/dev/a2ui", O_RDWR);
    require(fd >= 0, "proposal open");
    return fd;
}

static void release(int fd) {
    arm();
    require(close(fd) == 0, "proposal close");
}

static void put(int fd, const std::string& req) {
    arm();
    require(write(fd, req.data(), req.size()) == static_cast<ssize_t>(req.size()), "proposal write");
}

static void refused(int fd, const std::string& req, const char* scope) {
    arm();
    const auto start = Clock::now();
    errno = 0;
    const auto n = write(fd, req.data(), req.size());
    const int err = errno;
    std::printf("%s uid=%d write=%zd errno=%d expected=%d us=%ld\n",
                scope, getuid(), n, err, EAGAIN, elapsed(start));
    require(n == -1 && err == EAGAIN, "quota refusal");
}

static std::string response(int fd) {
    std::string reply;
    char buf[16384];
    for (;;) {
        arm();
        const auto n = read(fd, buf, sizeof(buf));
        require(n >= 0, "proposal read");
        if (n == 0) break;
        reply.append(buf, n);
        require(reply.size() <= 256 * 1024, "reply cap");
    }
    return reply;
}

static size_t projected(int fd) {
    const auto reply = response(fd);
    if (reply.find("\"projection\"") == std::string::npos)
        std::printf("projection refusal uid=%d reply=%s\n", getuid(), reply.c_str());
    const auto parsed = Json::parse(reply);
    require(parsed.contains("projection") && parsed.contains("token") &&
            parsed["token"].is_object() && parsed["token"].contains("id"),
            "valid projection and token");
    const auto projectionBytes = parsed["projection"].dump().size();
    std::printf("uid=%d projection_bytes=%zu reply_bytes=%zu\n",
                getuid(), projectionBytes, reply.size());
    require(projectionBytes <= 4096, "projection issuance limit");
    return reply.size();
}

static Json request(bool native, const std::string& wire) {
    if (native) {
        arm();
        const int coid = name_open("a2ui", 0);
        require(coid >= 0, "name_open");
        std::string reply(256 * 1024, '\0');
        arm();
        require(MsgSend(coid, wire.data(), wire.size(), reply.data(), reply.size()) == 0,
                "native request");
        arm();
        name_close(coid);
        return Json::parse(reply.c_str());
    }
    const int fd = proposal();
    put(fd, wire);
    const auto reply = response(fd);
    release(fd);
    return Json::parse(reply);
}

static Json admission(const Json& reply) {
    return {{"op", "admit"}, {"token", reply.at("token")},
            {"projection", reply.at("projection").dump()}};
}

static void signal(const std::string& wire) {
    arm();
    const int fd = open("/dev/a2ui_signals", O_WRONLY);
    require(fd >= 0, "signal open");
    put(fd, wire);
    release(fd);
}

static void stats(const char* role, std::vector<long> us) {
    std::sort(us.begin(), us.end());
    std::printf("progress role=%s uid=%d ok=%zu p50_us=%ld p95_us=%ld max_us=%ld\n", role,
                getuid(), us.size(), us[(us.size()*50 + 99)/100 - 1],
                us[(us.size()*95 + 99)/100 - 1], us.back());
}

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc != 3) return 2;
    const std::string mode = argv[1], param = argv[2];
    const bool capped = param == "capped";
    const auto req = payload(param == "large" || capped, capped ? 5 : 350);
    const auto uid = std::to_string(getuid());
    std::printf("mode=%s param=%s uid=%d euid=%d gid=%d request_bytes=%zu\n",
                argv[1], argv[2], getuid(), geteuid(), getgid(), req.size());
    if (mode == "oversize") {
        for (bool native : {true, false}) {
            const char* route = native ? "channel" : "resmgr";
            const auto reply = request(native, payload(true));
            std::printf("oversize route=%s response=%s\n", route, reply.dump().c_str());
            require(reply.contains("error") && !reply.contains("token") &&
                    reply.at("error").at("category") == "integrity" &&
                    reply.at("error").at("message") == "could not issue projection token",
                    "oversized projection refusal");
            const auto followup = request(native, payload(true, 5));
            require(followup.contains("projection") && followup.contains("token"),
                    "under-cap follow-up projection and token");
            const auto admitted = request(native, admission(followup).dump()).at("admit");
            std::printf("oversize recovery route=%s admit=%s\n", route, admitted.dump().c_str());
            require(admitted == "allow", "under-cap follow-up admission");
        }
        return 0;
    }
    if (mode == "uid") {
        rlimit limit {};
        require(getrlimit(RLIMIT_NOFILE, &limit) == 0, "getrlimit");
        std::printf("RLIMIT_NOFILE soft=%llu hard=%llu\n",
                    static_cast<unsigned long long>(limit.rlim_cur),
                    static_cast<unsigned long long>(limit.rlim_max));
        std::array<int, 5> fds{};
        for (auto& fd : fds) fd = proposal();
        for (size_t i = 0; i < 4; ++i) put(fds[i], req);
        refused(fds[4], req, "uid_5th");
        const auto bytes = projected(fds[0]);
        release(fds[0]);
        const auto start = Clock::now();
        put(fds[4], req);
        const auto recycled = projected(fds[4]);
        std::printf("uid_recycled existing_reply=%zu retry_reply=%zu retry_us=%ld\n",
                    bytes, recycled, elapsed(start));
        for (size_t i = 1; i < fds.size(); ++i) release(fds[i]);
    } else if (mode == "hold") {
        std::array<int, 4> fds{};
        for (auto& fd : fds) { fd = proposal(); put(fd, req); }
        size_t peak = 0;
        for (int fd : fds) peak = std::max(peak, projected(fd));
        std::printf("hold uid=%d slots=%zu max_reply=%zu\n", getuid(), fds.size(), peak);
        const auto dir = "/tmp/" + param;
        mark(dir + "-ready-" + uid);
        if (getuid() == 4720) {
            waitFor(dir + "-check");
            // A fresh write to an existing OCB must work at global capacity.
            put(fds[0], req);
            const auto reply = projected(fds[0]);
            std::printf("existing_slot_at_global_capacity uid=%d reply=%zu\n", getuid(), reply);
            mark(dir + "-checked");
            waitFor(dir + "-close");
            release(fds[0]);
            fds[0] = -1;
            mark(dir + "-closed");
        }
        waitFor(dir + "-end");
        for (int fd : fds) if (fd >= 0) release(fd);
    } else if (mode == "overflow") {
        const int fd = proposal();
        refused(fd, req, "global_33rd");
        const auto dir = "/tmp/" + param;
        mark(dir + "-refused");
        waitFor(dir + "-closed");
        const auto start = Clock::now();
        put(fd, req);
        const auto bytes = projected(fd);
        std::printf("global_retry_existing_rejected_fd uid=%d reply=%zu retry_us=%ld\n",
                    getuid(), bytes, elapsed(start));
        release(fd);
    } else if (mode == "traffic") {
        const bool isSignal = param == "signal";
        const bool native = param == "channel";
        auto trafficRequest = Json::parse(req);
        if (!native) trafficRequest["display"] = "passenger";
        const auto wire = trafficRequest.dump();
        std::vector<long> us;
        for (int i = 0; i < 24; ++i) {
            const auto start = Clock::now();
            if (isSignal) {
                signal(R"({"display":"driver","mask":0,"source":"delivered"})");
            } else {
                const auto first = request(native, wire);
                const auto reply = request(native, admission(first).dump());
                if (reply.at("admit") != "allow")
                    std::printf("traffic admission route=%s response=%s\n", param.c_str(),
                                reply.dump().c_str());
                require(reply.at("admit") == "allow", "traffic admission");
            }
            us.push_back(elapsed(start));
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        stats(argv[2], us);
    } else if (mode == "signal") {
        const auto json = Json::parse(param);
        signal(json.dump());
    } else if (mode == "state") {
        const bool fresh = param == "fresh";
        for (bool native : {true, false}) {
            const auto reply = request(native, req);
            std::printf("state route=%s mask=%s trustworthy=%s\n", native ? "channel" : "device",
                        reply.at("mask").dump().c_str(), reply.at("trustworthy").dump().c_str());
            require(reply.at("trustworthy") == fresh && reply.at("mask") == (fresh ? 0 : 511),
                    "expected signal state");
        }
    } else if (mode == "restart") {
        if (param == "before") {
            const auto body = admission(request(true, req));
            std::ofstream out("/tmp/hv-old-token.json");
            out << body.dump();
            require(static_cast<bool>(out), "save test token");
        } else {
            std::ifstream in("/tmp/hv-old-token.json");
            Json body;
            in >> body;
            const auto stale = request(true, body.dump()).at("admit");
            require(stale == "unsigned-projection", "old token refused after restart");
            const auto fresh = request(true, admission(request(true, req)).dump()).at("admit");
            require(fresh == "allow", "fresh token accepted after restart");
            std::printf("restart old=%s fresh=%s\n", stale.dump().c_str(), fresh.dump().c_str());
        }
    } else if (mode == "delay") {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::stoi(param)));
    } else if (mode == "mark") {
        mark(param);
    } else {
        return 2;
    }
}
