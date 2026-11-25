// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the portable drive endpoint (the exact logic both QNX
// seams serve).
#include <string>

#include "a2ui_test.h"
#include "endpoint.h"
#include "json.h"
#include "message.h"
#include "protocol_exception.h"

using namespace a2ui;

namespace {

Json driveRequest(int mask, bool trustworthy) {
    Json wire = Json::object();
    wire["surfaceId"] = "s";
    wire["version"] = "1.0";
    wire["catalogId"] = "automotive";
    Json store = Message::componentEntry("store", "Button");
    store["title"] = "Samsung Experience Store";
    store["action"] = "purchase";
    Json clip = Message::componentEntry("clip", "Video");
    clip["title"] = "Dart Disco NYC";
    Json root = Message::componentEntry("root", "Column");
    root["children"] = Json::array({"store", "clip"});
    wire["components"] = Json::array({store, clip, root});
    wire["root"] = "root";
    Json snapshot = Json::object();
    snapshot["display"] = "driver";
    snapshot["mask"] = mask;
    snapshot["trustworthy"] = trustworthy;
    wire["snapshot"] = snapshot;
    return wire;
}

}  // namespace

TEST(parkedProjectsWholeAndConfirmsPurchase) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x0, true)));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "CONFIRM");
    CHECK_EQ(response["projection"]["children"].size(), 2u);
    CHECK(response["removed"].empty());
}

TEST(drivingPrunesVideoAndRefusesPurchase) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x1ff, true)));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "REFUSE");
    CHECK_EQ(response["projection"]["children"].size(), 1u);
    CHECK_EQ(response["projection"]["children"][0]["id"].get<std::string>(), "store");
    CHECK_EQ(response["removed"].size(), 1u);
    CHECK_EQ(response["removed"][0]["type"].get<std::string>(), "Video");
}

TEST(untrustedDecidesAsFullyRestricted) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x0, false)));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "REFUSE");
    CHECK_EQ(response["trustworthy"].get<bool>(), false);
}

TEST(missingRootIsMalformed) {
    Json wire = driveRequest(0x0, true);
    wire.erase("root");
    bool threw = false;
    try {
        driveRequestFromJson(wire);
    } catch (const ProtocolException& e) {
        threw = true;
        CHECK(e.category() == ProtocolCategory::Malformed);
    }
    CHECK(threw);
}

TEST(transactionNeverThrowsAndShapesErrors) {
    std::string ok = driveTransaction(driveRequest(0x0, true).dump());
    CHECK(Json::parse(ok).contains("projection"));
    std::string bad = driveTransaction("{not json");
    Json error = Json::parse(bad);
    CHECK_EQ(error["error"]["category"].get<std::string>(), "malformed");
    std::string missing = driveTransaction(Json::object().dump());
    CHECK_EQ(Json::parse(missing)["error"]["category"].get<std::string>(), "malformed");
}

A2UI_TEST_MAIN()
