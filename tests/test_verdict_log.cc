// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the JSONL verdict log: line shape for drive/invoke/
// error transactions, unparseable inputs, and real file appends.
#include <chrono>
#include <cstdint>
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

// Production-shaped post timestamps (see test_endpoint.cc): synthetic small
// times would read as expired under the default staleness.
int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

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
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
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

TEST(admitLineCarriesVerdict) {
    ProjectionRegistry registry(7);
    EndpointContext ctx;
    ctx.registry = &registry;
    Json wire = Json::object();
    wire["op"] = "admit";
    wire["token"] = Json::object({{"id", "4242"}, {"tag", "1"}});
    wire["projection"] = "{}";
    std::string request = wire.dump();
    std::string reply = driveTransaction(request, ctx);
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine(request, reply));
    CHECK_EQ(line["op"].get<std::string>(), "admit");
    CHECK_EQ(line["admit"].get<std::string>(), "unsigned-projection");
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

TEST(largeValidReplyLogsFully) {
    // Replies legitimately run to 256 KiB: the verdict line must carry the
    // enforced values, not degrade to "unparseable". Many small nodes (not
    // one huge string) so the reply stays inside the reply budgets.
    Json reply = Json::object();
    reply["display"] = "driver";
    reply["mask"] = 0;
    // Nested groups (not one flat object) to stay inside maxKeysPerObject.
    Json decisions = Json::object();
    for (int g = 0; g < 20; ++g) {
        Json group = Json::object();
        for (int i = 0; i < 200; ++i) {
            group["action" + std::to_string(g * 200 + i)] = "ALLOW";
        }
        decisions["group" + std::to_string(g)] = group;
    }
    reply["decisions"] = decisions;
    std::string text = reply.dump();
    CHECK(text.size() > 64 * 1024);
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("{}", text));
    CHECK_EQ(line["display"].get<std::string>(), "driver");
    CHECK_EQ(line["mask"].get<int>(), 0);
    CHECK(line.contains("decisions"));
}

TEST(flatLargeDecisionsLogFully) {
    // A flat decisions object past the 256-key request budget still logs
    // (the reply budget covers the projection cap): no "unparseable".
    Json reply = Json::object();
    reply["display"] = "driver";
    reply["mask"] = 511;
    Json decisions = Json::object();
    for (int i = 0; i < 300; ++i) {
        decisions["action" + std::to_string(i)] = "REFUSE";
    }
    reply["decisions"] = decisions;
    Json line = Json::parse(a2ui_qnx::VerdictLog::formatLine("{}", reply.dump()));
    CHECK_EQ(line["display"].get<std::string>(), "driver");
    CHECK_EQ(line["mask"].get<int>(), 511);
    CHECK(line.contains("decisions"));
    CHECK_EQ(line["decisions"].size(), static_cast<std::size_t>(300));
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
