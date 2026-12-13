#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include "nlohmann/json.hpp"

using Json = nlohmann::ordered_json;
constexpr const char* saved = "/tmp/hv-token.json";
constexpr auto drive = R"({"surfaceId":"s","version":"1.0","catalogId":"automotive","components":[{"id":"root","component":"Column","children":[]}],"root":"root","display":"driver"})";

static Json request(const std::string& wire) {
    const int coid = name_open("a2ui", 0);
    if (coid < 0) {
        std::perror("name_open");
        std::exit(1);
    }
    std::string reply(256 * 1024, '\0');
    const auto rc = MsgSend(coid, wire.data(), wire.size(), reply.data(), reply.size());
    if (rc == -1) {
        std::perror("MsgSend");
        std::exit(1);
    }
    name_close(coid);
    return Json::parse(reply.c_str());
}

static void admit(const Json& body, const char* expected) {
    const auto observed = request(body.dump()).at("admit");
    std::printf("admit expected=%s observed=%s\n", expected, observed.dump().c_str());
    if (observed != expected) std::exit(1);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const bool issue = std::string(argv[1]) == "issue";
    Json old;
    if (!issue) {
        std::ifstream file(saved);
        file >> old;
        admit(old, "unsigned-projection");
    }
    const auto current = request(drive);
    const Json token = current.at("token");
    const Json body = {{"op", "admit"}, {"token", token}, {"projection", current.at("projection").dump()}};
    if (issue) {
        std::ofstream out(saved);
        out << body.dump();
        if (!out) return 1;
        std::printf("boot_token_id=%s boot_token_tag=%s\n", token.at("id").dump().c_str(), token.at("tag").dump().c_str());
    } else {
        if (old.at("token").at("id") != token.at("id")) return 1;
        admit(old, "projection-tampered");
    }
    admit(body, "allow");
}
