// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiActionPolicyTest.
#include "a2ui_test.h"
#include "action_policy.h"
#include "restriction_policy.h"

using namespace a2ui;

TEST(knownNamesClassifyByConsequence) {
    CHECK_EQ(static_cast<int>(classifyAction("play", std::nullopt)),
             static_cast<int>(ActionClass::Safe));
    CHECK_EQ(static_cast<int>(classifyAction("navigate", std::nullopt)),
             static_cast<int>(ActionClass::Navigation));
    CHECK_EQ(static_cast<int>(classifyAction("search", std::nullopt)),
             static_cast<int>(ActionClass::TextEntry));
    CHECK_EQ(static_cast<int>(classifyAction("purchase", std::nullopt)),
             static_cast<int>(ActionClass::Consequential));
    CHECK_EQ(static_cast<int>(classifyAction("delete", std::nullopt)),
             static_cast<int>(ActionClass::Destructive));
}

TEST(classificationIgnoresCaseAndSurroundingSpace) {
    CHECK_EQ(static_cast<int>(classifyAction("  PLAY ", std::nullopt)),
             static_cast<int>(ActionClass::Safe));
    CHECK_EQ(static_cast<int>(classifyAction("Delete", std::nullopt)),
             static_cast<int>(ActionClass::Destructive));
}

TEST(unknownActionIsDestructive) {
    // Unknown actions label most-severe. Decisions are unchanged either way
    // (Confirm parked, Refuse restricted); the label now says what an
    // unrecognized action really is.
    CHECK_EQ(static_cast<int>(classifyAction("frobnicate", std::nullopt)),
             static_cast<int>(ActionClass::Destructive));
    CHECK_EQ(static_cast<int>(classifyAction(std::nullopt, std::nullopt)),
             static_cast<int>(ActionClass::Destructive));
    CHECK_EQ(static_cast<int>(classifyAction("", std::nullopt)),
             static_cast<int>(ActionClass::Destructive));
}

TEST(agentDeclarationCanRaiseButNeverLower) {
    CHECK_EQ(static_cast<int>(classifyAction("play", ActionClass::Consequential)),
             static_cast<int>(ActionClass::Consequential));
    CHECK_EQ(static_cast<int>(classifyAction("purchase", ActionClass::Safe)),
             static_cast<int>(ActionClass::Consequential));
}

TEST(whileRestrictedConsequentialIsRefusedNotConfirmed) {
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Consequential, kFullyRestricted, true)),
             static_cast<int>(Decision::Refuse));
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Destructive, kNoVideo, true)),
             static_cast<int>(Decision::Refuse));
}

TEST(whileRestrictedNoDecisionIsEverConfirm) {
    for (ActionClass cls : {ActionClass::Safe, ActionClass::Navigation, ActionClass::TextEntry,
                            ActionClass::Consequential, ActionClass::Destructive}) {
        for (int mask : {kNoVideo, kNoKeyboard, kLimitContent, kFullyRestricted}) {
            CHECK(decideAction(cls, mask, true) != Decision::Confirm);
        }
    }
}

TEST(whenNotRestrictedConsequentialIsConfirmed) {
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Consequential, kBaseline, true)),
             static_cast<int>(Decision::Confirm));
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Safe, kBaseline, true)),
             static_cast<int>(Decision::Allow));
}

TEST(whileRestrictedSafeAndNavigationStillWork) {
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Safe, kFullyRestricted, true)),
             static_cast<int>(Decision::Allow));
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Navigation, kFullyRestricted, true)),
             static_cast<int>(Decision::Allow));
}

TEST(textEntryIsGatedByTheKeyboardBitNotByConsequence) {
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::TextEntry, kNoKeyboard, true)),
             static_cast<int>(Decision::Refuse));
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::TextEntry, kNoVideo, true)),
             static_cast<int>(Decision::Allow));
}

TEST(untrustworthyReadingDecidesAsFullyRestricted) {
    for (ActionClass cls : {ActionClass::Safe, ActionClass::Navigation, ActionClass::TextEntry,
                            ActionClass::Consequential, ActionClass::Destructive}) {
        CHECK(decideAction(cls, kBaseline, false) == decideAction(cls, kFullyRestricted, true));
    }
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Safe, kBaseline, false)),
             static_cast<int>(Decision::Allow));
    CHECK_EQ(static_cast<int>(decideAction(ActionClass::Consequential, kBaseline, false)),
             static_cast<int>(Decision::Refuse));
    CHECK(decideAction(ActionClass::Consequential, kBaseline, false) != Decision::Confirm);
}

A2UI_TEST_MAIN()
