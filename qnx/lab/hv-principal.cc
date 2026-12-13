#define main equiv_main
#include "qnx/botopia_equiv_probe.cc"
#undef main
#include <spawn.h>
#include <sys/wait.h>

extern char** environ;

int main(int argc, char** argv) {
    try {
        if (argc == 1) {
            termios mode{};
            check(tcgetattr(STDIN_FILENO, &mode) == 0, "tcgetattr");
            cfmakeraw(&mode);
            check(tcsetattr(STDIN_FILENO, TCSANOW, &mode) == 0, "tcsetattr");
            std::cout << "\nEQUIV_READY" << std::endl;
            for (std::string line; std::getline(std::cin, line);) {
                auto req = a2ui::Json::parse(line);
                const auto role = req.at("role").get<std::string>();
                std::string uid, type;
                if (role == "guest") { uid = "4711:4711"; type = "a2ui_guest_t"; }
                else if (role == "producer") { uid = "4712:4712"; type = "a2ui_signal_t"; }
                else if (role == "foreign") { uid = "4711:4711"; type = "hv_unrelated_t"; }
                else throw std::runtime_error("unknown principal");
                const char* cmd[] = {"/proc/boot/on", "-u", uid.c_str(), "-T", type.c_str(),
                                     "/proc/boot/hv-principal", line.c_str(), nullptr};
                pid_t child;
                auto rc = posix_spawn(&child, cmd[0], nullptr, nullptr,
                                      const_cast<char* const*>(cmd), environ);
                check(rc == 0, "posix_spawn");
                int status;
                check(waitpid(child, &status, 0) == child && status == 0, "principal exit");
            }
            return 0;
        }
        const auto req = a2ui::Json::parse(argv[1]);
        const auto seam = req.at("seam").get<std::string>();
        const auto payload = req.at("payload").get<std::string>();
        const auto signal = req.at("signal").get<bool>();
        const auto op = a2ui::Json::parse(payload).value("op", "");
        const auto readReply = !signal || op == "voice-invoke" || op == "voice-execute";
        a2ui::Json result = { {"case", req.at("case")}, {"seam", seam},
                              {"uid", geteuid()}, {"gid", getegid()},
                              {"role", req.at("role")} };
        errno = 0;
        try {
            result["reply"] = signal || seam == "resmgr" ? device(payload, signal, readReply)
                                                         : channel(payload);
        } catch (const std::exception& e) {
            const int saved = errno;
            result["error"] = e.what();
            result["errno"] = saved;
        }
        std::cout << "EQUIV_RECORD " << result.dump() << std::endl;
    } catch (const std::exception& e) {
        std::cout << "\nEQUIV_ERROR " << e.what() << std::endl;
        return 1;
    }
}
