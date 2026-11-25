// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of the A2uiActionClass contract (severity half of A2uiActionPolicyTest).
#include "a2ui_test.h"
#include "action_class.h"

using namespace a2ui;

TEST(severitiesAreStrictlyIncreasing) {
    CHECK_EQ(severityOf(ActionClass::Safe), 0);
    CHECK_EQ(severityOf(ActionClass::Navigation), 1);
    CHECK_EQ(severityOf(ActionClass::TextEntry), 2);
    CHECK_EQ(severityOf(ActionClass::Consequential), 3);
    CHECK_EQ(severityOf(ActionClass::Destructive), 4);
}

TEST(isAtLeastIsInclusive) {
    CHECK(isAtLeast(ActionClass::Consequential, ActionClass::Consequential));
    CHECK(isAtLeast(ActionClass::Destructive, ActionClass::Safe));
    CHECK(!isAtLeast(ActionClass::Safe, ActionClass::Navigation));
}

TEST(mostRestrictiveResolvesUpward) {
    CHECK_EQ(static_cast<int>(mostRestrictive(ActionClass::Safe, ActionClass::Destructive)),
             static_cast<int>(ActionClass::Destructive));
    CHECK_EQ(static_cast<int>(mostRestrictive(ActionClass::TextEntry, ActionClass::Navigation)),
             static_cast<int>(ActionClass::TextEntry));
}

TEST(fromStringIsExactAndCaseSensitive) {
    CHECK_EQ(static_cast<int>(*actionClassFromString("SAFE")), static_cast<int>(ActionClass::Safe));
    CHECK_EQ(static_cast<int>(*actionClassFromString("TEXT_ENTRY")),
             static_cast<int>(ActionClass::TextEntry));
    CHECK(!actionClassFromString("safe").has_value());
    CHECK(!actionClassFromString(" SAFE").has_value());
    CHECK(!actionClassFromString("").has_value());
}

A2UI_TEST_MAIN()
