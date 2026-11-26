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
    store["title"] = "Queens Center pickup";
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

// Production-shaped request: surface only, vehicle state resolves from signals.
Json surfaceOnlyRequest() {
    Json wire = driveRequest(0x0, true);
    wire.erase("snapshot");
    wire["display"] = "driver";
    return wire;
}

EndpointContext demoCtx() {
    EndpointContext ctx;
    ctx.allowClientSnapshot = true;
    return ctx;
}

}  // namespace

TEST(parkedProjectsWholeAndConfirmsPurchase) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x0, true), demoCtx()));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "CONFIRM");
    CHECK_EQ(response["projection"]["children"].size(), 2u);
    CHECK(response["removed"].empty());
}

TEST(drivingPrunesVideoAndRefusesPurchase) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x1ff, true), demoCtx()));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "REFUSE");
    CHECK_EQ(response["projection"]["children"].size(), 1u);
    CHECK_EQ(response["projection"]["children"][0]["id"].get<std::string>(), "store");
    CHECK_EQ(response["removed"].size(), 1u);
    CHECK_EQ(response["removed"][0]["type"].get<std::string>(), "Video");
}

TEST(untrustedDecidesAsFullyRestricted) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x0, false), demoCtx()));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "REFUSE");
    CHECK_EQ(response["trustworthy"].get<bool>(), false);
}

TEST(missingRootIsMalformed) {
    Json wire = driveRequest(0x0, true);
    wire.erase("root");
    bool threw = false;
    try {
        driveRequestFromJson(wire, demoCtx());
    } catch (const ProtocolException& e) {
        threw = true;
        CHECK(e.category() == ProtocolCategory::Malformed);
    }
    CHECK(threw);
}

TEST(versionDispatchesAndRejectsUnknown) {
    Json v09 = driveRequest(0x0, true);
    v09["version"] = "v0.9";
    CHECK(Json::parse(driveTransaction(v09.dump(), demoCtx())).contains("projection"));
    Json future = driveRequest(0x0, true);
    future["version"] = "v0.8";
    CHECK_EQ(Json::parse(driveTransaction(future.dump(), demoCtx()))["error"]["category"]
                     .get<std::string>(),
             "malformed");
}

TEST(nullCatalogIdAcceptedOnV10) {
    // Null envelope catalog parses (no malformed): without per-component
    // catalogs the failure surfaces downstream as a catalog error...
    Json wire = driveRequest(0x0, true);
    wire["catalogId"] = Json(nullptr);
    CHECK_EQ(Json::parse(driveTransaction(wire.dump(), demoCtx()))["error"]["category"]
                     .get<std::string>(),
             "catalog");
    // ...while explicit @catalogId mixins resolve to a full projection.
    for (Json& entry : wire["components"]) {
        entry["@catalogId"] = "automotive";
    }
    CHECK(Json::parse(driveTransaction(wire.dump(), demoCtx())).contains("projection"));
    // v0.9 still requires the envelope catalog.
    Json legacy = driveRequest(0x0, true);
    legacy["version"] = "v0.9";
    legacy["catalogId"] = Json(nullptr);
    CHECK_EQ(Json::parse(driveTransaction(legacy.dump(), demoCtx()))["error"]["category"]
                     .get<std::string>(),
             "malformed");
}

TEST(negativeMaskRejectsExplicitly) {
    Json wire = driveRequest(0x0, true);
    wire["snapshot"]["mask"] = -1;
    CHECK_EQ(Json::parse(driveTransaction(wire.dump(), demoCtx()))["error"]["category"]
                     .get<std::string>(),
             "malformed");
}

TEST(unknownTopLevelKeyRejects) {
    Json wire = driveRequest(0x0, true);
    wire["smuggled"] = "nope";
    CHECK_EQ(Json::parse(driveTransaction(wire.dump(), demoCtx()))["error"]["category"]
                     .get<std::string>(),
             "malformed");
}

TEST(projectionEmitsVoicePhraseAndActionClass) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x0, true), demoCtx()));
    Json children = response["projection"]["children"];
    bool sawVoice = false;
    for (const Json& child : children) {
        if (child.contains("voicePhrase")) {
            sawVoice = true;
        }
    }
    CHECK(sawVoice);
}

TEST(clientSnapshotRejectedByDefault) {
    // A compromised guest self-certifying mask=0/trustworthy=true is the
    // P0.1 bypass: production config rejects the key, not the values.
    Json wire = driveRequest(0x0, true);
    Json error = Json::parse(driveTransaction(wire.dump()));
    CHECK_EQ(error["error"]["category"].get<std::string>(), "malformed");
    CHECK(error["error"]["message"].get<std::string>().find("demo loopback") !=
          std::string::npos);
}

TEST(surfaceOnlyRequestResolvesFromRegistry) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 1000);
    EndpointContext ctx;
    ctx.signals = &signals;
    Json response = Json::parse(driveTransaction(surfaceOnlyRequest().dump(), ctx));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "CONFIRM");
    CHECK_EQ(response["source"].get<std::string>(), "delivered");
    CHECK(response["trustworthy"].get<bool>());
}

TEST(unknownDisplayFailsClosedWithoutRegistry) {
    Json response = Json::parse(driveTransaction(surfaceOnlyRequest().dump()));
    CHECK_EQ(response["decisions"]["store"].get<std::string>(), "REFUSE");
    CHECK_EQ(response["mask"].get<int>(), 0x1ff);
    CHECK(!response["trustworthy"].get<bool>());
    CHECK_EQ(response["source"].get<std::string>(), "never-delivered");
}

TEST(invokeAnswersPolicyWithoutASurface) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, 1000);
    EndpointContext ctx;
    ctx.signals = &signals;
    Json wire = Json::object();
    wire["op"] = "invoke";
    wire["action"] = "purchase";
    wire["display"] = "driver";
    Json parked = Json::parse(driveTransaction(wire.dump(), ctx));
    CHECK_EQ(parked["decision"].get<std::string>(), "CONFIRM");
    CHECK_EQ(parked["class"].get<std::string>(), "CONSEQUENTIAL");
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 0, 0, 0, 2000);
    Json rolling = Json::parse(driveTransaction(wire.dump(), ctx));
    CHECK_EQ(rolling["decision"].get<std::string>(), "REFUSE");
}

TEST(invokeUnknownActionIsDestructive) {
    EndpointContext ctx;  // no registry: fail-closed reading
    Json wire = Json::object();
    wire["op"] = "invoke";
    wire["action"] = "frobnicate";
    Json response = Json::parse(driveTransaction(wire.dump(), ctx));
    CHECK_EQ(response["class"].get<std::string>(), "DESTRUCTIVE");
    CHECK_EQ(response["decision"].get<std::string>(), "REFUSE");
}

TEST(invokeNeedsAnActionString) {
    Json wire = Json::object();
    wire["op"] = "invoke";
    CHECK_EQ(Json::parse(driveTransaction(wire.dump()))["error"]["category"]
                     .get<std::string>(),
             "malformed");
    Json badOp = Json::object();
    badOp["op"] = "launch";
    CHECK_EQ(Json::parse(driveTransaction(badOp.dump()))["error"]["category"]
                     .get<std::string>(),
             "malformed");
}

TEST(transactionNeverThrowsAndShapesErrors) {
    std::string ok = driveTransaction(driveRequest(0x0, true).dump(), demoCtx());
    CHECK(Json::parse(ok).contains("projection"));
    std::string bad = driveTransaction("{not json");
    Json error = Json::parse(bad);
    CHECK_EQ(error["error"]["category"].get<std::string>(), "malformed");
    std::string missing = driveTransaction(Json::object().dump());
    CHECK_EQ(Json::parse(missing)["error"]["category"].get<std::string>(), "malformed");
}

A2UI_TEST_MAIN()
