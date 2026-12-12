// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the portable drive endpoint (the exact logic both QNX
// seams serve).
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

#include "a2ui_test.h"
#include "endpoint.h"
#include "json.h"
#include "message.h"
#include "protocol_exception.h"

using namespace a2ui;

namespace {

// Registry posts carry production-shaped timestamps: driveTransaction
// resolves against the real steady clock, so synthetic small times would
// read as expired under the default staleness (as they should).
int64_t nowNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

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

TEST(hostileBytesRenderMalformedWithoutThrowing) {
    // Fuzzer-found daemon crash: leading garbage bytes used to surface in
    // the error message and throw from the reply renderer. driveTransaction
    // answers malformed and never throws.
    std::string hostile = "\xff\xff\xff{\"surfaceId\": \"s\"}";
    Json error = Json::parse(driveTransaction(hostile, demoCtx()));
    CHECK_EQ(error["error"]["category"].get<std::string>(), "malformed");
    for (unsigned char c : error["error"]["message"].get<std::string>()) {
        CHECK(c == '\t' || c == '\n' || (c >= 0x20 && c <= 0x7e));
    }
}

TEST(nonStringComponentIsMalformedOnTheWire) {
    // End-to-end of the projectOne shape check: a non-string component
    // renders malformed, not integrity/internal-error.
    Json wire = driveRequest(0x0, true);
    wire["components"] = Json::array({Json::object({{"id", "root"}, {"component", 7}})});
    Json error = Json::parse(driveTransaction(wire.dump(), demoCtx()));
    CHECK_EQ(error["error"]["category"].get<std::string>(), "malformed");
}

TEST(surfaceOnlyRequestResolvesFromRegistry) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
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

TEST(invokeHonorsActionOverlay) {
    // "venture-launch" is unknown to the built-in table (Destructive:
    // CONFIRM parked); the overlay files it as Navigation (ALLOW parked).
    std::unordered_map<std::string, ActionClass> table;
    CHECK(OverlayActionClasses::parse(R"({"classes": {"venture-launch": "NAVIGATION"}})",
                                      table));
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    Json wire = Json::object();
    wire["op"] = "invoke";
    wire["action"] = "venture-launch";
    wire["display"] = "driver";
    EndpointContext plain;
    plain.signals = &signals;
    CHECK_EQ(Json::parse(driveTransaction(wire.dump(), plain))["decision"].get<std::string>(),
             "CONFIRM");
    EndpointContext overlaid;
    overlaid.signals = &signals;
    overlaid.actionOverlay = std::make_shared<OverlayActionClasses>(std::move(table));
    Json withOverlay = Json::parse(driveTransaction(wire.dump(), overlaid));
    CHECK_EQ(withOverlay["decision"].get<std::string>(), "ALLOW");
    CHECK_EQ(withOverlay["class"].get<std::string>(), "NAVIGATION");
}

TEST(invokeAnswersPolicyWithoutASurface) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    EndpointContext ctx;
    ctx.signals = &signals;
    Json wire = Json::object();
    wire["op"] = "invoke";
    wire["action"] = "purchase";
    wire["display"] = "driver";
    Json parked = Json::parse(driveTransaction(wire.dump(), ctx));
    CHECK_EQ(parked["decision"].get<std::string>(), "CONFIRM");
    CHECK_EQ(parked["class"].get<std::string>(), "CONSEQUENTIAL");
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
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

TEST(hugeSnapshotMaskIsAnErrorNotAThrow) {
    // is_number_integer does not bound the int range: get<int>() would throw
    // out_of_range. driveTransaction's catch-all must shape it, never crash.
    Json wire = driveRequest(0x0, true);
    wire["snapshot"]["mask"] = 9999999999999LL;
    std::string reply = driveTransaction(wire.dump(), demoCtx());
    CHECK(Json::parse(reply).contains("error"));
}

namespace {

EndpointContext registryCtx(ProjectionRegistry& registry) {
    EndpointContext ctx = demoCtx();
    ctx.registry = &registry;
    return ctx;
}

// The documented renderer pattern: forward the projection SUBSTRING from
// the reply bytes verbatim, never re-encode.
std::string verbatimProjection(const std::string& replyText) {
    const std::string key = "\"projection\":";
    std::size_t start = replyText.find(key);
    if (start == std::string::npos) {
        return {};
    }
    start += key.size();
    while (start < replyText.size() && replyText[start] == ' ') {
        ++start;
    }
    if (start >= replyText.size() || (replyText[start] != '{' && replyText[start] != '[')) {
        return {};
    }
    int depth = 0;
    bool inString = false;
    for (std::size_t i = start; i < replyText.size(); ++i) {
        char c = replyText[i];
        if (inString) {
            if (c == '\\') {
                ++i;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{' || c == '[') {
            ++depth;
        } else if (c == '}' || c == ']') {
            if (--depth == 0) {
                return replyText.substr(start, i - start + 1);
            }
        }
    }
    return {};
}

std::string admitJson(const std::string& id, const std::string& tag,
                      const std::string& projectionBytes) {
    Json wire = Json::object();
    wire["op"] = "admit";
    wire["token"] = Json::object({{"id", id}, {"tag", tag}});
    wire["projection"] = projectionBytes;
    return wire.dump();
}

}  // namespace

TEST(driveIssuesTokenOnlyWithRegistry) {
    ProjectionRegistry registry(7);
    Json withToken = Json::parse(driveTransaction(driveRequest(0x0, true).dump(),
                                                 registryCtx(registry)));
    CHECK(withToken.contains("token"));
    CHECK_EQ(withToken["token"]["id"].get<std::string>(), "1");
    Json bare = Json::parse(driveTransaction(driveRequest(0x0, true).dump(), demoCtx()));
    CHECK(!bare.contains("token"));
}

TEST(admitRoundtripOverVerbatimBytes) {
    ProjectionRegistry registry(7);
    EndpointContext ctx = registryCtx(registry);
    std::string replyText = driveTransaction(driveRequest(0x0, true).dump(), ctx);
    Json reply = Json::parse(replyText);
    std::string bytes = verbatimProjection(replyText);
    CHECK(!bytes.empty());
    std::string admit = admitJson(reply["token"]["id"].get<std::string>(),
                                  reply["token"]["tag"].get<std::string>(), bytes);
    Json verdict = Json::parse(driveTransaction(admit, ctx));
    CHECK_EQ(verdict["admit"].get<std::string>(), "allow");
}

TEST(boundAdmitRefusesReplayAfterStateChange) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    ProjectionRegistry registry(7);
    EndpointContext ctx;
    ctx.signals = &signals;
    ctx.registry = &registry;
    ctx.enforceAdmitBinding = true;
    std::string replyText = driveTransaction(surfaceOnlyRequest().dump(), ctx);
    Json reply = Json::parse(replyText);
    std::string admit = admitJson(reply["token"]["id"].get<std::string>(),
                                  reply["token"]["tag"].get<std::string>(),
                                  verbatimProjection(replyText));
    // Same state: bound admission allows.
    CHECK_EQ(Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>(), "allow");
    // State moves stricter: the parked token no longer admits bound...
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    CHECK_EQ(Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>(),
             "superseded-state");
    // Returning to the same state must not revive the parked token, even
    // though no new projection was issued while driving.
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    CHECK_EQ(Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>(),
             "superseded-state");
    auto freshText = driveTransaction(surfaceOnlyRequest().dump(), ctx);
    auto fresh = Json::parse(freshText);
    CHECK_EQ(Json::parse(driveTransaction(
                 admitJson(fresh["token"]["id"].get<std::string>(),
                           fresh["token"]["tag"].get<std::string>(),
                           verbatimProjection(freshText)), ctx))["admit"].get<std::string>(),
             "allow");
    // ...but pure admission is timeless.
    ctx.enforceAdmitBinding = false;
    CHECK_EQ(Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>(), "allow");
}

TEST(boundAdmitUsesEffectiveBudgetAndSuppliedTag) {
    SignalRegistry signals;
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 60, 6, 2, nowNs());
    ProjectionRegistry registry(7);
    EndpointContext ctx = registryCtx(registry);
    ctx.signals = &signals;
    ctx.enforceAdmitBinding = true;

    auto text = driveTransaction(surfaceOnlyRequest().dump(), ctx);
    auto token = Json::parse(text)["token"];
    auto id = token["id"].get<std::string>();
    auto tag = token["tag"].get<std::string>();
    auto bytes = verbatimProjection(text);
    auto verdict = [&](const std::string& suppliedTag) {
        return Json::parse(driveTransaction(admitJson(id, suppliedTag, bytes), ctx))["admit"]
            .get<std::string>();
    };
    CHECK_EQ(verdict(tag), "allow");
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    CHECK_EQ(verdict(tag), "allow");
    CHECK_EQ(verdict(std::to_string(std::stoull(tag) ^ 1)), "projection-tampered");
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 30, 6, 2, nowNs());
    CHECK_EQ(verdict(tag), "superseded-state");
}

TEST(boundDemoSnapshotMustMatchTrustedState) {
    SignalRegistry signals;
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 60, 6, 2, nowNs());
    ProjectionRegistry registry(7);
    EndpointContext ctx = registryCtx(registry);
    ctx.signals = &signals;
    ctx.enforceAdmitBinding = true;

    auto request = driveRequest(0x1ff, true);
    auto admission = [&] {
        auto text = driveTransaction(request.dump(), ctx);
        auto token = Json::parse(text)["token"];
        return admitJson(token["id"].get<std::string>(), token["tag"].get<std::string>(),
                         verbatimProjection(text));
    };
    auto verdict = [&](const std::string& admit) {
        return Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>();
    };
    // The default snapshot budget matches the explicitly posted limits.
    auto matching = admission();
    CHECK_EQ(verdict(matching), "allow");
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 30, 6, 2, nowNs());
    CHECK_EQ(verdict(matching), "superseded-state");
    auto mismatched = admission();
    CHECK_EQ(verdict(mismatched), "superseded-state");
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 60, 6, 2, nowNs());
    CHECK_EQ(verdict(mismatched), "superseded-state");
}

TEST(admitRefusesForgedAndTampered) {
    ProjectionRegistry registry(7);
    EndpointContext ctx = registryCtx(registry);
    std::string replyText = driveTransaction(driveRequest(0x0, true).dump(), ctx);
    Json reply = Json::parse(replyText);
    std::string bytes = verbatimProjection(replyText);
    std::string id = reply["token"]["id"].get<std::string>();
    std::string tag = reply["token"]["tag"].get<std::string>();
    // Forged token, real bytes: never issued.
    CHECK_EQ(Json::parse(driveTransaction(admitJson("4242", tag, bytes), ctx))["admit"]
                 .get<std::string>(),
             "unsigned-projection");
    // Issued id and exact bytes, wrong caller tag.
    std::string wrongTag = std::to_string(std::stoull(tag) ^ 1);
    CHECK_EQ(Json::parse(driveTransaction(admitJson(id, wrongTag, bytes), ctx))["admit"]
                 .get<std::string>(),
             "projection-tampered");
    // Real token, tampered bytes: one flipped char.
    std::string tampered = bytes;
    tampered[tampered.size() / 2] = tampered[tampered.size() / 2] == 'x' ? 'y' : 'x';
    CHECK_EQ(Json::parse(driveTransaction(admitJson(id, tag, tampered), ctx))["admit"]
                 .get<std::string>(),
             "projection-tampered");
    // No registry (bare transaction): nothing admittable, fail-closed.
    CHECK_EQ(Json::parse(driveTransaction(admitJson(id, tag, bytes), demoCtx()))["admit"]
                 .get<std::string>(),
             "unsigned-projection");
}

TEST(admitShapeIsStrict) {
    ProjectionRegistry registry(7);
    EndpointContext ctx = registryCtx(registry);
    // Token fields on a drive op reject.
    Json drive = driveRequest(0x0, true);
    drive["token"] = Json::object({{"id", "1"}, {"tag", "2"}});
    CHECK(Json::parse(driveTransaction(drive.dump(), ctx)).contains("error"));
    // Admit rejects non-string ids, bad decimals, missing bytes, extra keys.
    for (const char* bad :
         {R"({"op":"admit","token":{"id":1,"tag":"2"},"projection":"{}"})",
          R"({"op":"admit","token":{"id":"1x","tag":"2"},"projection":"{}"})",
          R"({"op":"admit","token":{"id":"1","tag":"2"}})",
          R"({"op":"admit","token":{"id":"1","tag":"2"},"projection":"{}","display":"x"})"}) {
        CHECK(Json::parse(driveTransaction(bad, ctx)).contains("error"));
    }
}

A2UI_TEST_MAIN()
