// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiHandoffTest: re-projection, never forwarding.
#include "a2ui_test.h"
#include "handoff.h"
#include "pruner.h"
#include "restriction_policy.h"
#include "test_helpers.h"
#include "value_limits.h"

using namespace a2ui;

namespace {

Component storeSurface() {
    // A Column with a Video child and an interactive purchase Button.
    Component::Builder column(ComponentType::Column);
    column.addChild(leaf(ComponentType::Video, "trailer"));
    Component::Builder button(ComponentType::Button);
    button.setId("buy").setTitle("Buy").setAction("purchase");
    column.addChild(std::move(button).build());
    return std::move(column).build();
}

HandoffEndpoint driver() {
    return HandoffEndpoint::of(allowedComponents(kFullyRestricted), ValueLimits::failClosed(),
                               kFullyRestricted, true);
}

HandoffEndpoint passenger() {
    return HandoffEndpoint::of(allowedComponents(kBaseline), ValueLimits::unrestricted(), kBaseline,
                               true);
}

}  // namespace

TEST(restrictedToUnrestrictedRestoresWhatWasDropped) {
    Component projected = storeSurface();
    HandoffResult result = reprojectHandoff(projected, driver(), passenger());
    CHECK(result.atSource.has_value());
    CHECK(result.atDestination.has_value());
    // Source (driver) lost the Video; destination (passenger) kept it.
    CHECK_EQ(countOfType(&*result.atSource, ComponentType::Video), 0);
    CHECK_EQ(countOfType(&*result.atDestination, ComponentType::Video), 1);
    CHECK(result.netComponentsRemoved() < 0);
}

TEST(consequentialIsConfirmAtSourceAndRefuseAtDestination) {
    Component projected = storeSurface();
    // Compose on the passenger display, hand to the driver.
    HandoffResult result = reprojectHandoff(projected, passenger(), driver());
    CHECK_EQ(static_cast<int>(result.decisionsAtSource.at("buy")),
             static_cast<int>(Decision::Confirm));
    CHECK_EQ(static_cast<int>(result.decisionsAtDestination.at("buy")),
             static_cast<int>(Decision::Refuse));
    CHECK(result.redecided().count("buy") == 1);
}

TEST(destinationDecisionsDoNotDependOnSourceState) {
    Component projected = storeSurface();
    HandoffResult fromDriver = reprojectHandoff(projected, driver(), passenger());
    // Same destination state reached from itself: identical verdicts.
    HandoffResult fromSelf = reprojectHandoff(projected, passenger(), passenger());
    CHECK(fromDriver.decisionsAtDestination == fromSelf.decisionsAtDestination);
}

TEST(prunedComponentCarriesNoDecisionThere) {
    // Video pruned at the driver display: no entry, not a REFUSE entry.
    Component::Builder column(ComponentType::Column);
    Component::Builder video(ComponentType::Video);
    video.setId("v").setTitle("clip").setAction("play");
    column.addChild(std::move(video).build());
    HandoffResult result = reprojectHandoff(std::move(column).build(), passenger(), driver());
    CHECK(result.decisionsAtDestination.find("v") == result.decisionsAtDestination.end());
}

TEST(handingOffToAnEmptyDisplayYieldsNothing) {
    Component projected = storeSurface();
    HandoffEndpoint nothing =
        HandoffEndpoint::of(ComponentSet(), ValueLimits::unrestricted(), kBaseline, true);
    HandoffResult result = reprojectHandoff(projected, passenger(), nothing);
    CHECK(!result.atDestination.has_value());
    CHECK(result.decisionsAtDestination.empty());
}

TEST(valueLimitsTravelWithTheDestination) {
    Component::Builder column(ComponentType::Column);
    column.addChild(leaf(ComponentType::Text, "a very long title indeed"));
    Component projected = std::move(column).build();
    // Same types as the passenger side, but a 10-char string budget.
    HandoffEndpoint tight =
        HandoffEndpoint::of(allowedComponents(kBaseline),
                            ValueLimits::degenerateForTesting(10, 100, 100), kBaseline, true);
    HandoffResult result = reprojectHandoff(projected, passenger(), tight);
    CHECK(result.atDestination.has_value());
    CHECK_EQ(result.atDestination->children()[0].title().value_or(""), "a very lo\xE2\x80\xA6");
    // The source side (unrestricted) kept the full title.
    CHECK_EQ(result.atSource->children()[0].title().value_or(""), "a very long title indeed");
}

A2UI_TEST_MAIN()
