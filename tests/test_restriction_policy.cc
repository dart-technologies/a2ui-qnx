// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiRestrictionPolicyTest (constants pinned to android.car.jar values).
#include "a2ui_test.h"
#include "restriction_policy.h"
#include "test_helpers.h"

using namespace a2ui;

TEST(constantsMatchThePlatform) {
    CHECK_EQ(kBaseline, 0x0);
    CHECK_EQ(kNoDialpad, 0x1);
    CHECK_EQ(kNoFiltering, 0x2);
    CHECK_EQ(kLimitStringLength, 0x4);
    CHECK_EQ(kNoKeyboard, 0x8);
    CHECK_EQ(kNoVideo, 0x10);
    CHECK_EQ(kLimitContent, 0x20);
    CHECK_EQ(kNoSetup, 0x40);
    CHECK_EQ(kNoTextMessage, 0x80);
    CHECK_EQ(kNoVoiceTranscription, 0x100);
    CHECK_EQ(kFullyRestricted, 0x1ff);
}

TEST(baselineAllowsTheWholeCatalog) {
    ComponentSet all;
    all.set();
    CHECK(allowedComponents(kBaseline) == all);
}

TEST(fullyRestrictedPrunesToTheGlanceableSet) {
    ComponentSet glanceable = setOf({ComponentType::Text, ComponentType::Icon, ComponentType::Row,
                                     ComponentType::Column, ComponentType::Divider,
                                     ComponentType::Button});
    CHECK(allowedComponents(kFullyRestricted) == glanceable);
    CHECK(failClosedComponents() == glanceable);
}

TEST(singleBitIsNotTheComposite) {
    // Every single bit keeps strictly more than the glanceable six.
    for (int bit = 0x1; bit <= 0x100; bit <<= 1) {
        CHECK(allowedComponents(bit).count() > failClosedComponents().count());
    }
}

TEST(almostFullyRestrictedIsNotFullyRestricted) {
    CHECK(allowedComponents(0x1fe) != allowedComponents(kFullyRestricted));
}

TEST(futureBitsAlongsideTheCompositeStillReadAsFullyRestricted) {
    CHECK(allowedComponents(0x1ff | 0x400) == allowedComponents(kFullyRestricted));
}

TEST(twoBitsComposeByIntersection) {
    // NO_KEYBOARD drops TextField+DateTimeInput; NO_VIDEO drops Video.
    ComponentSet both = allowedComponents(kNoKeyboard | kNoVideo);
    CHECK(!both.test(indexOf(ComponentType::TextField)));
    CHECK(!both.test(indexOf(ComponentType::DateTimeInput)));
    CHECK(!both.test(indexOf(ComponentType::Video)));
    CHECK(both.test(indexOf(ComponentType::AudioPlayer)));
    CHECK(both.test(indexOf(ComponentType::Button)));
}

TEST(unknownBitsNeverWidenTheSet) {
    ComponentSet all;
    all.set();
    CHECK(allowedComponents(0x0 | 0x800) == all);
}

TEST(noVideoKeepsAudio) {
    ComponentSet set = allowedComponents(kNoVideo);
    CHECK(!set.test(indexOf(ComponentType::Video)));
    CHECK(set.test(indexOf(ComponentType::AudioPlayer)));
}

TEST(limitContentKeepsListButDropsDepth) {
    ComponentSet set = allowedComponents(kLimitContent);
    CHECK(set.test(indexOf(ComponentType::List)));
    CHECK(!set.test(indexOf(ComponentType::Video)));
    CHECK(!set.test(indexOf(ComponentType::Tabs)));
    CHECK(!set.test(indexOf(ComponentType::Modal)));
}

TEST(listeningNeedsBothTheBitAndATrustworthyReading) {
    CHECK(allowsListening(kBaseline, true));
    CHECK(!allowsListening(kBaseline, false));
    CHECK(!allowsListening(kNoVoiceTranscription, true));
    CHECK(allowsVoiceTranscription(kBaseline));
    CHECK(!allowsVoiceTranscription(kNoVoiceTranscription));
    CHECK(!allowsVoiceTranscription(kFullyRestricted));
    CHECK(allowsVoiceTranscription(kNoVideo));
}

A2UI_TEST_MAIN()
