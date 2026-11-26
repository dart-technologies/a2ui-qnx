// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the JSONL verdict log: line shape for drive/invoke/
// error transactions, unparseable inputs, and real file appends.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <unistd.h>

#include "a2ui_test.h"
#include "endpoint.h"
#include "verdict_log.h"

using namespace a2ui;

namespace {

EndpointContext demoCtx() {
    EndpointContext ctx;
    ctx.allowClientSnapshot = true;
    return ctx;
}

Json driveRequest() {
    Json wire = Json::object();
    wire["surfaceId"] = "s";
    wire["version"] = "1.0";
    wire["catalogId"] = "automotive";
    Json store = Json::object();
    store["id"] = "store";
    store["component"] = "Button";
    store["action"] = "purchase";
    Json root = Json::object();
    root["id"] = "root";
    root["component"] = "Column";
    root["children"] = Json::array({"store"});
    wire["components"] = Json::array({store, root});
    wire["root"] = "root";
    Json snapshot = Json::object();
    snapshot["mask"] = 0;
    snapshot["trustworthy"] = true;
    wire["snapshot"] = snapshot;
    return wire;
}

}  // namespace

TEST(driveLineCarriesVerdictsAndProvenance) {
    std::string request = driveRequest().dump();
    std::string reply = driveTransaction(request, demoCtx());
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine(request, reply));
    CHECK_EQ(line["op"].get<std::string>(), "drive");
    CHECK_EQ(line["surface"].get<std::string>(), "s");
    CHECK_EQ(line["mask"].get<int>(), 0);
    CHECK_EQ(line["source"].get<std::string>(), "demo");
    CHECK_EQ(line["decisions"]["store"].get<std::string>(), "CONFIRM");
}

TEST(invokeLineCarriesDecision) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 1000);
    EndpointContext ctx;
    ctx.signals = &signals;
    Json wire = Json::object();
    wire["op"] = "invoke";
    wire["action"] = "purchase";
    wire["display"] = "driver";
    std::string request = wire.dump();
    std::string reply = driveTransaction(request, ctx);
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine(request, reply));
    CHECK_EQ(line["op"].get<std::string>(), "invoke");
    CHECK_EQ(line["action"].get<std::string>(), "purchase");
    CHECK_EQ(line["decision"].get<std::string>(), "CONFIRM");
}

TEST(errorLineCarriesCategory) {
    std::string reply = driveTransaction("{not json}", demoCtx());
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("{not json}", reply));
    CHECK_EQ(line["error"].get<std::string>(), "malformed");
}

TEST(unparseableRequestLogsDegradedLine) {
    // Garbage request, valid reply: the line degrades (unknown fields) rather
    // than hiding a reply we did produce.
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("\xff\xfe", "{}"));
    CHECK_EQ(line["op"].get<std::string>(), "drive");
    CHECK_EQ(line["display"].get<std::string>(), "?");
    CHECK_EQ(line["mask"].get<int>(), -1);
}

TEST(appendsToRealFile) {
    char path[] = "/tmp/a2ui-verdict-test-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd != -1);
    close(fd);
    {
        a2ui_qnx::VerdictLog log(path);
        std::string request = driveRequest().dump();
        log.append(request, driveTransaction(request, demoCtx()));
        log.append("{bad", driveTransaction("{bad", demoCtx()));
    }
    std::ifstream file(path);
    std::string first, second;
    std::getline(file, first);
    std::getline(file, second);
    CHECK(Json::parse(first).contains("decisions"));
    CHECK_EQ(Json::parse(second)["error"].get<std::string>(), "malformed");
    std::remove(path);
}

A2UI_TEST_MAIN()
