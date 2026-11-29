// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiMessageProcessorTest + RejectionTest + DisplayBinderTest.
#include <string>
#include <vector>

#include "a2ui_test.h"
#include "display_binder.h"
#include "message_processor.h"
#include "protocol_exception.h"
#include "protocol_versions.h"
#include "restriction_policy.h"

using namespace a2ui;

namespace {

struct FakeReader : MessageProcessor::RestrictionReader {
    int mask = kBaseline;
    bool ok = true;
    int activeRestrictions() override { return mask; }
    bool isTrustworthy() override { return ok; }
};

struct FakeSink : MessageProcessor::ActionSink {
    int calls = 0;
    std::string lastAction;
    void onAction(const std::string&, const std::string&, const std::string& action,
                  const Json&) override {
        ++calls;
        lastAction = action;
    }
};

struct FakeOutcome : DisplayBinder::Outcome {
    Decision last = Decision::Refuse;
    void onDecided(const Component&, Decision decision) override { last = decision; }
};

MessageProcessor makeProcessor() {
    return MessageProcessor("automotive", {"v0.9", "1.0"});
}

Json entry(const std::string& id, const std::string& component) {
    return Message::componentEntry(id, component);
}

}  // namespace

TEST(unnegotiatedVersionIsRefused) {
    MessageProcessor processor = makeProcessor();
    CHECK_THROWS_CATEGORY(processor.process(Message::createSurface("v0.8", "s", "automotive")),
                          ProtocolException, ProtocolCategory::Catalog);
}

TEST(createTwiceIsIntegrityError) {
    MessageProcessor processor = makeProcessor();
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    CHECK_THROWS_CATEGORY(processor.process(Message::createSurface("v0.9", "s", "automotive")),
                          ProtocolException, ProtocolCategory::Integrity);
}

TEST(foreignCatalogIsRefused) {
    MessageProcessor processor = makeProcessor();
    CHECK_THROWS_CATEGORY(processor.process(Message::createSurface("v0.9", "s", "other")),
                          ProtocolException, ProtocolCategory::Catalog);
}

TEST(pre10CreateNeedsACatalog) {
    MessageProcessor processor = makeProcessor();
    Message v09;
    v09.kind = MessageKind::CreateSurface;
    v09.version = "v0.9";
    v09.surfaceId = "s";
    v09.catalogId = std::nullopt;
    CHECK_THROWS_CATEGORY(processor.process(v09), ProtocolException,
                          ProtocolCategory::Malformed);
    // ...while v1.0 without a default catalog is accepted at create time.
    processor.process(
        Message::createSurfaceV1("s", std::nullopt, {}, Json::object(), Json::object(), false));
}

TEST(updateUnknownSurfaceIsIntegrityError) {
    MessageProcessor processor = makeProcessor();
    std::vector<Json> components = {entry("a", "Text")};
    CHECK_THROWS_CATEGORY(
        processor.process(Message::updateComponents("v0.9", "ghost", components)), ProtocolException,
        ProtocolCategory::Integrity);
}

TEST(versionMismatchIsMalformed) {
    MessageProcessor processor = makeProcessor();
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    std::vector<Json> components = {entry("a", "Text")};
    CHECK_THROWS_CATEGORY(processor.process(Message::updateComponents("1.0", "s", components)),
                          ProtocolException, ProtocolCategory::Malformed);
}

TEST(outOfCatalogTypeRefusedAtIngest) {
    MessageProcessor processor = makeProcessor();
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    std::vector<Json> components = {entry("a", "Frobnicate")};
    CHECK_THROWS_CATEGORY(processor.process(Message::updateComponents("v0.9", "s", components)),
                          ProtocolException, ProtocolCategory::Catalog);
}

TEST(pre10RejectsAtPrefixedKeys) {
    MessageProcessor processor = makeProcessor();
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json bad = entry("a", "Text");
    bad["@catalogId"] = "automotive";
    CHECK_THROWS_CATEGORY(processor.process(Message::updateComponents("v0.9", "s", {bad})),
                          ProtocolException, ProtocolCategory::Malformed);
}

TEST(v1AcceptsKnownMixinsRejectsUnknownAndDoubled) {
    MessageProcessor processor = makeProcessor();
    processor.process(Message::createSurfaceV1("s", "automotive", {}, Json::object(), Json::object(),
                                               false));
    Json ok = entry("a", "Text");
    ok["@catalogId"] = "automotive";
    processor.process(Message::updateComponents("1.0", "s", {ok}));

    Json unknown = entry("b", "Text");
    unknown["@frobnicate"] = 1;
    CHECK_THROWS_CATEGORY(processor.process(Message::updateComponents("1.0", "s", {unknown})),
                          ProtocolException, ProtocolCategory::Malformed);

    Json doubled = entry("c", "Text");
    doubled["@metadata"] = Json::object();
    doubled["metadata"] = Json::object();
    CHECK_THROWS_CATEGORY(processor.process(Message::updateComponents("1.0", "s", {doubled})),
                          ProtocolException, ProtocolCategory::Malformed);
}

TEST(failedUpdateLeavesNoTrace) {
    MessageProcessor processor = makeProcessor();
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    std::vector<Json> components = {entry("good", "Text"), entry("bad", "Frobnicate")};
    CHECK_THROWS_CATEGORY(processor.process(Message::updateComponents("v0.9", "s", components)),
                          ProtocolException, ProtocolCategory::Catalog);
    CHECK(processor.surface("s")->components().empty());
}

TEST(processAllRollsBackTheBatch) {
    MessageProcessor processor = makeProcessor();
    std::vector<Message> trace = {
        Message::createSurface("v0.9", "s", "automotive"),
        Message::updateComponents("v0.9", "s", {entry("a", "Frobnicate")}),
    };
    CHECK_THROWS_CATEGORY(processor.processAll(trace), ProtocolException, ProtocolCategory::Catalog);
    CHECK(processor.surface("s") == nullptr);
}

TEST(dispatchReachesSinkOnlyOnAllow) {
    MessageProcessor processor = makeProcessor();
    auto sink = std::make_shared<FakeSink>();
    auto reader = std::make_shared<FakeReader>();
    processor.setActionSink(sink);
    processor.setRestrictionReader(reader);
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json button = entry("b", "Button");
    button["action"] = "purchase";
    processor.process(Message::updateComponents("v0.9", "s", {button}));

    reader->mask = kBaseline;
    CHECK_EQ(static_cast<int>(processor.dispatchAction("s", "b", "purchase", Json(nullptr))),
             static_cast<int>(Decision::Confirm));
    CHECK_EQ(sink->calls, 0);

    Json mute = entry("m", "Button");
    mute["action"] = "mute";
    processor.process(Message::updateComponents("v0.9", "s", {mute}));
    CHECK_EQ(static_cast<int>(processor.dispatchAction("s", "m", "mute", Json(nullptr))),
             static_cast<int>(Decision::Allow));
    CHECK_EQ(sink->calls, 1);
    CHECK_EQ(sink->lastAction, "mute");
}

TEST(dispatchValidatesOwnership) {
    MessageProcessor processor = makeProcessor();
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json button = entry("b", "Button");
    button["action"] = "play";
    processor.process(Message::updateComponents("v0.9", "s", {button}));
    CHECK_THROWS_CATEGORY(processor.dispatchAction("s", "b", "purchase", Json(nullptr)),
                          ProtocolException, ProtocolCategory::Integrity);
}

TEST(confirmDecidesAgainAtAnswerTime) {
    MessageProcessor processor = makeProcessor();
    auto sink = std::make_shared<FakeSink>();
    auto reader = std::make_shared<FakeReader>();
    processor.setActionSink(sink);
    processor.setRestrictionReader(reader);
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json button = entry("b", "Button");
    button["action"] = "purchase";
    processor.process(Message::updateComponents("v0.9", "s", {button}));

    // Parked at ask time, driving at answer time: the confirmation refuses.
    reader->mask = kFullyRestricted;
    CHECK_EQ(static_cast<int>(processor.confirmAction("s", "b", "purchase", Json(nullptr))),
             static_cast<int>(Decision::Refuse));
    CHECK_EQ(sink->calls, 0);

    reader->mask = kBaseline;
    CHECK_EQ(static_cast<int>(processor.confirmAction("s", "b", "purchase", Json(nullptr))),
             static_cast<int>(Decision::Confirm));
    CHECK_EQ(sink->calls, 1);
}

TEST(unwiredHostStaysGated) {
    MessageProcessor processor = makeProcessor();
    auto sink = std::make_shared<FakeSink>();
    processor.setActionSink(sink);
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json button = entry("b", "Button");
    button["action"] = "purchase";
    processor.process(Message::updateComponents("v0.9", "s", {button}));
    // Default reader: fully restricted + untrustworthy.
    CHECK_EQ(static_cast<int>(processor.dispatchAction("s", "b", "purchase", Json(nullptr))),
             static_cast<int>(Decision::Refuse));
    CHECK_EQ(sink->calls, 0);
}

TEST(voiceDispatchesOnlyWhatIsRendered) {
    MessageProcessor processor = makeProcessor();
    auto sink = std::make_shared<FakeSink>();
    auto reader = std::make_shared<FakeReader>();
    processor.setActionSink(sink);
    processor.setRestrictionReader(reader);
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json play = entry("p", "Button");
    play["action"] = "play";
    play["title"] = "Play";
    processor.process(Message::updateComponents("v0.9", "s", {play}));
    Component rendered = processor.surface("s")->project("p");

    CHECK_EQ(static_cast<int>(processor.dispatchByVoice("s", "  PLAY ", &rendered)),
             static_cast<int>(MessageProcessor::VoiceOutcome::Dispatched));
    CHECK_EQ(sink->calls, 1);
    CHECK_EQ(static_cast<int>(processor.dispatchByVoice("s", "stop", &rendered)),
             static_cast<int>(MessageProcessor::VoiceOutcome::NoMatch));
    CHECK_EQ(static_cast<int>(processor.dispatchByVoice("s", std::nullopt, &rendered)),
             static_cast<int>(MessageProcessor::VoiceOutcome::NoMatch));
    CHECK_EQ(static_cast<int>(processor.dispatchByVoice("s", "play", nullptr)),
             static_cast<int>(MessageProcessor::VoiceOutcome::NoMatch));
}

TEST(voiceAmbiguityRunsNothing) {
    MessageProcessor processor = makeProcessor();
    auto sink = std::make_shared<FakeSink>();
    processor.setActionSink(sink);
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json a = entry("a", "Button");
    a["action"] = "play";
    a["title"] = "Play";
    Json b = entry("b", "Button");
    b["action"] = "play";
    b["title"] = "Play";
    processor.process(Message::updateComponents("v0.9", "s", {a, b}));
    // Rendered tree with both buttons (projection needs a root; build one).
    Json root = entry("r", "Column");
    root["children"] = Json::array({"a", "b"});
    processor.process(Message::updateComponents("v0.9", "s", {root}));
    Component rendered = processor.surface("s")->project("r");
    CHECK_EQ(static_cast<int>(processor.dispatchByVoice("s", "play", &rendered)),
             static_cast<int>(MessageProcessor::VoiceOutcome::Ambiguous));
    CHECK_EQ(sink->calls, 0);
}

TEST(displayBinderRejectsNullReaderOrOutcome) {
    MessageProcessor processor = makeProcessor();
    auto reader = std::make_shared<FakeReader>();
    auto outcome = std::make_shared<FakeOutcome>();
    bool threwReader = false, threwOutcome = false;
    try {
        DisplayBinder binder(processor, "s", nullptr, outcome);
    } catch (const ProtocolException& e) {
        threwReader = e.category() == ProtocolCategory::Integrity;
    }
    try {
        DisplayBinder binder(processor, "s", reader, nullptr);
    } catch (const ProtocolException& e) {
        threwOutcome = e.category() == ProtocolCategory::Integrity;
    }
    CHECK(threwReader);
    CHECK(threwOutcome);
}

TEST(displayBinderRereadsLiveState) {
    MessageProcessor processor = makeProcessor();
    auto reader = std::make_shared<FakeReader>();
    auto outcome = std::make_shared<FakeOutcome>();
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json button = entry("b", "Button");
    button["action"] = "purchase";
    processor.process(Message::updateComponents("v0.9", "s", {button}));
    DisplayBinder binder(processor, "s", reader, outcome);
    Component rendered = processor.surface("s")->project("b");

    reader->mask = kBaseline;
    auto parked = binder.decisionFor(rendered);
    CHECK(parked.has_value());
    CHECK_EQ(static_cast<int>(*parked), static_cast<int>(Decision::Confirm));

    reader->mask = kFullyRestricted;
    auto driving = binder.decisionFor(rendered);
    CHECK(driving.has_value());
    CHECK_EQ(static_cast<int>(*driving), static_cast<int>(Decision::Refuse));

    Component::Builder text(ComponentType::Text);
    CHECK(!binder.decisionFor(std::move(text).build()).has_value());
}

TEST(displayBinderInvokeAndConfirm) {
    MessageProcessor processor = makeProcessor();
    auto reader = std::make_shared<FakeReader>();
    auto outcome = std::make_shared<FakeOutcome>();
    auto sink = std::make_shared<FakeSink>();
    processor.setActionSink(sink);
    processor.process(Message::createSurface("v0.9", "s", "automotive"));
    Json mute = entry("m", "Button");
    mute["action"] = "mute";
    processor.process(Message::updateComponents("v0.9", "s", {mute}));
    DisplayBinder binder(processor, "s", reader, outcome);
    Component rendered = processor.surface("s")->project("m");

    binder.onInvoke(rendered);
    CHECK_EQ(static_cast<int>(outcome->last), static_cast<int>(Decision::Allow));
    CHECK_EQ(sink->calls, 1);

    Json buy = entry("b", "Button");
    buy["action"] = "purchase";
    processor.process(Message::updateComponents("v0.9", "s", {buy}));
    Component renderedBuy = processor.surface("s")->project("b");
    CHECK_EQ(static_cast<int>(binder.confirm(renderedBuy)), static_cast<int>(Decision::Confirm));
}

A2UI_TEST_MAIN()
