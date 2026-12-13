#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <fcntl.h>
#include <sched.h>
#include <string>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <unistd.h>
#include "nlohmann/json.hpp"

using Json = nlohmann::ordered_json;
constexpr auto drive = R"({"surfaceId":"s","version":"1.0","catalogId":"automotive","components":[{"id":"root","component":"Column","children":[]}],"root":"root","display":"driver"})";

static bool denied(int error) { return error == EACCES || error == EPERM; }

static Json request(bool channel, const std::string& wire) {
    std::string reply(256 * 1024, '\0');
    if (channel) {
        int fd = name_open("a2ui", 0);
        if (fd < 0 || MsgSend(fd, wire.data(), wire.size(), reply.data(), reply.size()) < 0) {
            std::perror("native proposal");
            std::exit(1);
        }
        name_close(fd);
    } else {
        int fd = open("/dev/a2ui", O_RDWR);
        if (fd < 0 || write(fd, wire.data(), wire.size()) != static_cast<ssize_t>(wire.size())) {
            std::perror("resmgr proposal");
            std::exit(1);
        }
        auto len = read(fd, reply.data(), reply.size());
        if (len < 0) {
            std::perror("resmgr read");
            std::exit(1);
        }
        reply.resize(len);
        close(fd);
    }
    return Json::parse(reply.c_str());
}

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string mode = argv[1];
    std::printf("uid=%d euid=%d gid=%d egid=%d\n", getuid(), geteuid(), getgid(), getegid());
    if (mode == "delay" && argc == 3) return sleep(atoi(argv[2])) == 0 ? 0 : 1;
    if (mode == "deny-channel") {
        int fd = name_open("a2ui", 0);
        const int e = errno;
        std::printf("name_open rc=%d errno=%d\n", fd, e);
        return fd == -1 && (e == EACCES || e == EPERM) ? 0 : 1;
    }
    if (mode == "restricted-attach") {
        const int chid = ChannelCreate(_NTO_CHF_PRIVATE);
        if (chid == -1) { std::perror("ChannelCreate(private)"); return 2; }
        dispatch_t* dpp = dispatch_create_channel(chid, 0);
        if (!dpp) { std::perror("dispatch_create_channel"); return 2; }
        resmgr_connect_funcs_t connect {};
        resmgr_io_funcs_t io {};
        iofunc_attr_t attr {};
        iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect, _RESMGR_IO_NFUNCS, &io);
        iofunc_attr_init(&attr, S_IFNAM | 0600, nullptr, nullptr);
        const int rc = resmgr_attach(dpp, nullptr, "/dev/hv-a2ui-reserved", _FTYPE_ANY, 0,
                                     &connect, &io, &attr);
        const int error = errno;
        std::printf("reserved resmgr_attach rc=%d errno=%d\n", rc, error);
        if (rc >= 0) resmgr_detach(dpp, rc, _RESMGR_DETACH_ALL);
        dispatch_destroy(dpp);
        return rc == -1 && denied(error) ? 0 : 1;
    }
    if (mode == "restricted-priority") {
        struct _sched_info info {};
        if (SchedInfo(0, SCHED_FIFO, &info) != 0) { std::perror("SchedInfo"); return 2; }
        const int priority = info.priority_priv + 1;
        struct sched_param param {};
        param.sched_priority = priority;
        const int rc = sched_setscheduler(0, SCHED_FIFO, &param);
        const int error = errno;
        std::printf("requested=%d priority_priv=%d priority_max=%d scheduler rc=%d errno=%d\n",
                    priority, info.priority_priv, info.priority_max, rc, error);
        return rc == -1 && denied(error) ? 0 : 1;
    }
    if (mode == "seed-audit" && argc == 3) {
        const std::string seed = "{\"seed\":\"" + std::string(1024 * 1024 - 12, 'x') + "\"}\n";
        std::ofstream out(argv[2]);
        out << seed;
        out.close();
        std::printf("rotation seed bytes=%zu\n", seed.size());
        return out && seed.size() == 1024 * 1024 ? 0 : 1;
    }
    if (mode == "signal-on-proposal" && argc == 3) {
        const auto reply = request(std::string(argv[2]) == "channel",
            R"({"op":"signal","display":"driver","mask":511,"source":"delivered"})");
        std::printf("signal-on-proposal response=%s\n", reply.dump().c_str());
        return reply.contains("error") ? 0 : 1;
    }
    if (mode == "short-lived-signal") {
        constexpr char wire[] =
            R"({"display":"driver","mask":0,"source":"delivered","maxStalenessMs":3000})";
        const int fd = open("/dev/a2ui_signals", O_RDWR);
        if (fd < 0) { std::perror("signal open"); return 1; }
        const auto written = write(fd, wire, sizeof(wire) - 1);
        char reply[1024] = {};
        const auto received = read(fd, reply, sizeof(reply) - 1);
        close(fd);
        std::printf("signal written=%zd reply=%s\n", written, reply);
        return written == sizeof(wire) - 1 && received > 0 &&
                       Json::parse(reply) == Json::parse(wire) ? 0 : 1;
    }
    if (mode == "mutate" && argc == 3) {
        const int fd = open(argv[2], O_RDWR);
        if (fd < 0) { std::perror("metadata control open"); return 2; }
        const int cm = fchmod(fd, 0777);
        const int cmError = errno;
        const int co = fchown(fd, getuid(), getgid());
        const int coError = errno;
        close(fd);
        std::printf("fchmod rc=%d errno=%d fchown rc=%d errno=%d\n",
                    cm, cmError, co, coError);
        return cm == -1 && denied(cmError) && co == -1 && denied(coError) ? 0 : 1;
    }
    if (mode == "private-dir" && argc == 3) {
        if (mkdir(argv[2], 0700) == 0) return 0;
        std::perror("mkdir(private audit directory)");
        return 1;
    }
    if ((mode == "deny" || mode == "deny-read") && argc == 3) {
        int fd = open(argv[2], mode == "deny-read" ? O_RDONLY : O_RDWR);
        const int e = errno;
        std::printf("open %s rc=%d errno=%d\n", argv[2], fd, e);
        return fd == -1 && (e == EACCES || e == EPERM) ? 0 : 1;
    }
    if (mode == "metadata" && argc == 4) {
        struct stat sb {};
        if (stat(argv[2], &sb) != 0) return 1;
        std::printf("%s owner=%d group=%d mode=%04o\n", argv[2], sb.st_uid, sb.st_gid, sb.st_mode & 07777);
        return sb.st_uid == 0 && sb.st_gid == static_cast<gid_t>(atoi(argv[3])) &&
               (sb.st_mode & 07777) == 0660 ? 0 : 1;
    }
    if (mode == "foreign") {
        std::ifstream f("/tmp/foreign-fixture");
        std::string line;
        std::getline(f, line);
        std::printf("foreign owner sees: %s\n", line.c_str());
        return line == "foreign fixture" ? 0 : 1;
    }
    if (mode == "admit" && (argc == 4 || argc == 5)) {
        const bool channel = std::string(argv[2]) == "channel";
        const auto first = request(channel, drive);
        const Json body = {{"op", "admit"}, {"token", first.at("token")},
                           {"projection", first.at("projection").dump()}};
        const auto admit = request(channel, body.dump()).at("admit");
        std::printf("transport=%s mask=%s trustworthy=%s admit=%s\n", argv[2],
                    first.at("mask").dump().c_str(), first.at("trustworthy").dump().c_str(),
                    admit.dump().c_str());
        const bool trustMatches = argc == 4 || first.at("trustworthy") == (std::string(argv[4]) == "true");
        return first.at("mask") == atoi(argv[3]) && admit == "allow" && trustMatches ? 0 : 1;
    }
    if (mode == "lines" && argc == 4) {
        std::ifstream f(argv[2]);
        std::string line;
        unsigned lines = 0;
        while (std::getline(f, line)) {
            const auto entry = Json::parse(line, nullptr, false);
            if (!entry.is_object()) return 1;
            ++lines;
        }
        std::printf("valid JSONL verdict records=%u expected=%s\n", lines, argv[3]);
        return lines == static_cast<unsigned>(atoi(argv[3])) ? 0 : 1;
    }
    return 2;
}
