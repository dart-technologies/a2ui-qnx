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
#include "restriction_policy.h"

using namespace a2ui;

namespace {

AdmissionKey testKey() {
    AdmissionKey key{};
    for (size_t i = 0; i < key.size(); ++i) {
        key[i] = static_cast<uint8_t>(i + 7);
    }
    return key;
}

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

TEST(drivingPrunesVideoAndPurchaseButton) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x1ff, true), demoCtx()));
    CHECK(response["decisions"].empty());
    CHECK(response["projection"]["children"].empty());
    CHECK_EQ(response["removed"].size(), 2u);
    CHECK_EQ(response["removed"][0]["type"].get<std::string>(), "Video");
    CHECK_EQ(response["removed"][1]["type"].get<std::string>(), "Button");
}

TEST(untrustedProjectsAsFullyRestricted) {
    Json response = processDriveRequest(driveRequestFromJson(driveRequest(0x0, false), demoCtx()));
    CHECK(response["decisions"].empty());
    CHECK(response["projection"]["children"].empty());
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
    CHECK(response["decisions"].empty());
    CHECK(response["projection"]["children"].empty());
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

TEST(drivingStripsDiceTouchTargetsButAllowsTrustedVoiceInvoke) {
    const Json drive = Json::parse(R"({
        "op":"drive","surfaceId":"dice","version":"1.0","display":"driver","root":"root",
        "components":[
            {"id":"root","component":"Column","children":["route"]},
            {"id":"route","component":"Row","children":["route-next","open","details","route-hero"]},
            {"id":"route-next","component":"Text","title":"Next step"},
            {"id":"open","component":"Button","action":"open"},
            {"id":"details","component":"Text","action":"select","title":"Route detail"},
            {"id":"route-hero","component":"Text","title":"Route overview"}
        ]
    })");
    SignalRegistry signals;
    ProjectionRegistry registry(testKey());
    EndpointContext ctx;
    ctx.signals = &signals;
    ctx.registry = &registry;
    auto project = [&] { return Json::parse(driveTransaction(drive.dump(), ctx)); };

    signals.update("driver", kBaseline, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    const Json parked = project();
    const auto& parkedRoute = parked.at("projection").at("children").at(0).at("children");
    CHECK_EQ(parkedRoute.size(), 4u);
    CHECK_EQ(parkedRoute.at(0).at("id").get<std::string>(), "route-next");
    CHECK_EQ(parkedRoute.at(1).at("id").get<std::string>(), "open");
    CHECK_EQ(parked.at("decisions").at("open").get<std::string>(), "ALLOW");
    CHECK(parked.at("removed").empty());

    const Json removed = {{{"id", "details"}, {"type", "Text"}},
                          {{"id", "open"}, {"type", "Button"}},
                          {{"id", "route-next"}, {"type", "Text"}}};
    for (int mask : {kNoSetup, kFullyRestricted}) {
        signals.update("driver", mask, RestrictionsSource::Delivered, 0, 1, 3, nowNs());
        const Json moving = project();
        CHECK_EQ(moving.at("mask").get<int>(), mask);
        CHECK(moving.at("trustworthy").get<bool>());
        const auto& movingRoute = moving.at("projection").at("children").at(0).at("children");
        CHECK_EQ(movingRoute.size(), 1u);
        CHECK_EQ(movingRoute.at(0).at("id").get<std::string>(), "route-hero");
        CHECK(moving.at("decisions").empty());
        CHECK(moving.at("classes").empty());
        CHECK(moving.at("removed") == removed);
        for (const char* action : {"navigate", "open", "select"}) {
            Json invoke = {{"op", "invoke"}, {"action", action}, {"display", "driver"}};
            const Json guest = Json::parse(driveTransaction(invoke.dump(), ctx));
            CHECK_EQ(guest.at("decision").get<std::string>(), "REFUSE");
            CHECK(!guest.contains("actionToken"));
            invoke["op"] = "voice-invoke";
            CHECK(Json::parse(driveTransaction(invoke.dump(), ctx)).contains("error"));
            const Json voice = Json::parse(trustedVoiceTransaction(invoke, ctx));
            CHECK_EQ(voice.at("mask").get<int>(), mask);
            CHECK_EQ(voice.at("decision").get<std::string>(), "ALLOW");
            invoke["actionToken"] = voice.at("actionToken");
            invoke["op"] = "execute";
            const Json guestExecute = Json::parse(driveTransaction(invoke.dump(), ctx));
            CHECK_EQ(guestExecute.at("execute").get<std::string>(), "wrong-executor");
            invoke["op"] = "voice-execute";
            CHECK(Json::parse(driveTransaction(invoke.dump(), ctx)).contains("error"));
            const Json voiceExecute = Json::parse(trustedVoiceTransaction(invoke, ctx));
            CHECK_EQ(voiceExecute.at("execute").get<std::string>(), "allow");
        }
    }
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

std::string flipHexChar(std::string hex) {
    if (!hex.empty()) {
        hex.back() = (hex.back() == '0') ? '1' : '0';
    }
    return hex;
}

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
                      const std::string& projectionBytes,
                      const std::optional<std::string>& display = std::nullopt) {
    Json wire = Json::object();
    wire["op"] = "admit";
    wire["token"] = Json::object({{"v", kTokenVersion}, {"id", id}, {"tag", tag}});
    wire["projection"] = projectionBytes;
    if (display.has_value()) {
        wire["display"] = *display;
    }
    return wire.dump();
}

}  // namespace

TEST(driveIssuesTokenOnlyWithRegistry) {
    ProjectionRegistry registry(testKey());
    Json withToken = Json::parse(driveTransaction(driveRequest(0x0, true).dump(),
                                                 registryCtx(registry)));
    CHECK(withToken.contains("token"));
    CHECK_EQ(withToken["token"]["v"].get<uint32_t>(), kTokenVersion);
    CHECK_EQ(withToken["token"]["id"].get<std::string>(), "1");
    CHECK_EQ(withToken["token"]["tag"].get<std::string>().size(), 64u);
    Json bare = Json::parse(driveTransaction(driveRequest(0x0, true).dump(), demoCtx()));
    CHECK(!bare.contains("token"));
}

TEST(driveRefusesProjectionTooLargeToAdmit) {
    ProjectionRegistry registry(testKey());
    Json wire = driveRequest(0x0, true);
    wire["components"][0]["title"] = std::string(4096, 'x');
    Json reply = Json::parse(driveTransaction(wire.dump(), registryCtx(registry)));
    CHECK(!reply.contains("token"));
    CHECK(!reply.contains("projection"));
    CHECK_EQ(reply["error"]["category"].get<std::string>(), "integrity");
    CHECK_EQ(reply["error"]["message"].get<std::string>(), "could not issue projection token");
}

TEST(invokeRefusesOversizedDisplayOnDirectEndpoint) {
    ProjectionRegistry registry(testKey());
    DriveRequest request;
    request.op = "invoke";
    request.invokeAction = "dismiss";
    request.snapshot.display = std::string(4097, 'd');
    request.snapshot.mask = kBaseline;
    request.snapshot.trustworthy = true;
    CHECK_THROWS_CATEGORY(processDriveRequest(request, registryCtx(registry)),
                          ProtocolException, ProtocolCategory::Integrity);
}

TEST(admitRoundtripOverVerbatimBytes) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    ProjectionRegistry registry(testKey());
    EndpointContext ctx = registryCtx(registry);
    ctx.signals = &signals;
    std::string replyText = driveTransaction(driveRequest(0x0, true).dump(), ctx);
    Json reply = Json::parse(replyText);
    std::string bytes = verbatimProjection(replyText);
    CHECK(!bytes.empty());
    std::string admit = admitJson(reply["token"]["id"].get<std::string>(),
                                  reply["token"]["tag"].get<std::string>(), bytes);
    Json verdict = Json::parse(driveTransaction(admit, ctx));
    CHECK_EQ(verdict["admit"].get<std::string>(), "allow");
    // Repeated admission is idempotent (re-render does not consume projection token).
    CHECK_EQ(Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>(), "allow");
    // Optional display binding succeeds on matching display, refuses cross-display.
    std::string admitMatch = admitJson(reply["token"]["id"].get<std::string>(),
                                       reply["token"]["tag"].get<std::string>(), bytes, "driver");
    CHECK_EQ(Json::parse(driveTransaction(admitMatch, ctx))["admit"].get<std::string>(), "allow");
    std::string admitWrong =
        admitJson(reply["token"]["id"].get<std::string>(),
                  reply["token"]["tag"].get<std::string>(), bytes, "passenger");
    CHECK_EQ(Json::parse(driveTransaction(admitWrong, ctx))["admit"].get<std::string>(),
             "projection-tampered");
}

TEST(boundAdmitRefusesReplayAfterStateChange) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    ProjectionRegistry registry(testKey());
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
    ctx.enforceAdmitBinding = false;
#ifdef A2UI_HARDENED_PROFILE
    // Hardened profile enforces state-bound admission unconditionally.
    CHECK_EQ(Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>(),
             "superseded-state");
#else
    // Non-hardened profile allows timeless pure admission when binding is off.
    CHECK_EQ(Json::parse(driveTransaction(admit, ctx))["admit"].get<std::string>(), "allow");
#endif
}

TEST(boundAdmitUsesEffectiveBudgetAndSuppliedTag) {
    SignalRegistry signals;
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 60, 6, 2, nowNs());
    ProjectionRegistry registry(testKey());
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
    CHECK_EQ(verdict(flipHexChar(tag)), "projection-tampered");
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 30, 6, 2, nowNs());
    CHECK_EQ(verdict(tag), "superseded-state");
}

TEST(boundDemoSnapshotMustMatchTrustedState) {
    SignalRegistry signals;
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 60, 6, 2, nowNs());
    ProjectionRegistry registry(testKey());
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
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    ProjectionRegistry registry(testKey());
    EndpointContext ctx = registryCtx(registry);
    ctx.signals = &signals;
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
    std::string wrongTag = flipHexChar(tag);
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

TEST(admitShapeIsStrictAndRejectsLegacyV1) {
    ProjectionRegistry registry(testKey());
    EndpointContext ctx = registryCtx(registry);
    const std::string validTag(64, 'a');
    // Token fields on a drive op reject.
    Json drive = driveRequest(0x0, true);
    drive["token"] = Json::object({{"v", 2}, {"id", "1"}, {"tag", validTag}});
    CHECK(Json::parse(driveTransaction(drive.dump(), ctx)).contains("error"));
    // Legacy v1 tokens (no v, v=1, decimal tag), wrong version, uppercase hex,
    // short hex, non-string ids, missing bytes, and extra keys all reject.
    const std::string upperTag(64, 'A');
    for (const std::string& bad : {
             std::string(R"({"op":"admit","token":{"id":"1","tag":"2"},"projection":"{}"})"),
             std::string(R"({"op":"admit","token":{"v":1,"id":"1","tag":")") + validTag +
                 R"raw("},"projection":"{}"})raw",
             std::string(R"({"op":"admit","token":{"v":3,"id":"1","tag":")") + validTag +
                 R"raw("},"projection":"{}"})raw",
             std::string(R"({"op":"admit","token":{"v":2,"id":"1","tag":")") + upperTag +
                 R"raw("},"projection":"{}"})raw",
             std::string(R"({"op":"admit","token":{"v":2,"id":"1","tag":"abcd"},"projection":"{}"})"),
             std::string(R"({"op":"admit","token":{"v":2,"id":1,"tag":")") + validTag +
                 R"raw("},"projection":"{}"})raw",
             std::string(R"({"op":"admit","token":{"v":2,"id":"1x","tag":")") + validTag +
                 R"raw("},"projection":"{}"})raw",
             std::string(R"({"op":"admit","token":{"v":2,"id":"1","tag":")") + validTag +
                 R"raw("}})raw",
             std::string(R"({"op":"admit","token":{"v":2,"id":"1","tag":")") + validTag +
                 R"raw(","extra":1},"projection":"{}"})raw",
             std::string(R"({"op":"admit","token":{"v":2,"id":"1","tag":")") + validTag +
                 R"raw("},"projection":"{}","smuggled":1})raw",
         }) {
        CHECK(Json::parse(driveTransaction(bad, ctx)).contains("error"));
    }
}

TEST(invokeAndExecuteSeparateActionAuthorization) {
    SignalRegistry signals;
    signals.update("driver", 0x0, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    ProjectionRegistry registry(testKey());
    EndpointContext ctx;
    ctx.signals = &signals;
    ctx.registry = &registry;
    ctx.enforceAdmitBinding = true;

    // 1. Parked: purchase is CONFIRM -> issues v2 actionToken, but untrusted
    // guest execute cannot reach "allow" without verified confirmation evidence.
    Json invokeReq = Json::object({{"op", "invoke"}, {"display", "driver"}, {"action", "purchase"}});
    Json invokeReply = Json::parse(driveTransaction(invokeReq.dump(), ctx));
    CHECK_EQ(invokeReply["decision"].get<std::string>(), "CONFIRM");
    CHECK(invokeReply.contains("actionToken"));
    Json actionTok = invokeReply["actionToken"];
    CHECK_EQ(actionTok["v"].get<uint32_t>(), kTokenVersion);
    CHECK_EQ(actionTok["nonce"].get<std::string>().size(), 32u);
    CHECK_EQ(actionTok["tag"].get<std::string>().size(), 64u);

    // 2. Tampered action or display fails closed before confirmation check.
    Json badAction = Json::object({{"op", "execute"},
                                   {"display", "driver"},
                                   {"action", "navigate"},
                                   {"actionToken", actionTok}});
    CHECK_EQ(Json::parse(driveTransaction(badAction.dump(), ctx))["execute"].get<std::string>(),
             "action-tampered");

    // 3. Valid execute on a CONFIRM action refuses without confirmation evidence.
    Json execReq = Json::object({{"op", "execute"},
                                 {"display", "driver"},
                                 {"action", "purchase"},
                                 {"actionToken", actionTok}});
    CHECK_EQ(Json::parse(driveTransaction(execReq.dump(), ctx))["execute"].get<std::string>(),
             "confirmation-required");

    // 4. ALLOW action (dismiss) executes once and rejects duplicate execution.
    Json allowInvoke = Json::object({{"op", "invoke"}, {"display", "driver"}, {"action", "dismiss"}});
    Json allowReply = Json::parse(driveTransaction(allowInvoke.dump(), ctx));
    CHECK_EQ(allowReply["decision"].get<std::string>(), "ALLOW");
    CHECK(allowReply.contains("actionToken"));
    Json allowExec = Json::object({{"op", "execute"},
                                   {"display", "driver"},
                                   {"action", "dismiss"},
                                   {"actionToken", allowReply["actionToken"]}});
    CHECK_EQ(Json::parse(driveTransaction(allowExec.dump(), ctx))["execute"].get<std::string>(),
             "allow");
    CHECK_EQ(Json::parse(driveTransaction(allowExec.dump(), ctx))["execute"].get<std::string>(),
             "duplicate-action");

    // 5. Driving: purchase is REFUSE -> no actionToken issued.
    signals.update("driver", 0x1ff, RestrictionsSource::Delivered, 0, 0, 0, nowNs());
    Json refusedReply = Json::parse(driveTransaction(invokeReq.dump(), ctx));
    CHECK_EQ(refusedReply["decision"].get<std::string>(), "REFUSE");
    CHECK(!refusedReply.contains("actionToken"));
}

A2UI_TEST_MAIN()
