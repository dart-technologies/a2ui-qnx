// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiValueLimitsTest.
#include "a2ui_test.h"
#include "restriction_policy.h"
#include "value_limits.h"

using namespace a2ui;

TEST(unrestrictedLimitsDescribeThemselvesAsUnlimited) {
    ValueLimits limits = ValueLimits::unrestricted();
    CHECK(limits.isUnrestricted());
    CHECK_EQ(limits.toString(), "ValueLimits{string=unlimited, items=unlimited, depth=unlimited}");
}

TEST(failClosedLimitsAreSixtySixTwo) {
    ValueLimits limits = ValueLimits::failClosed();
    CHECK(!limits.isUnrestricted());
    CHECK_EQ(limits.maxStringLength(), 60);
    CHECK_EQ(limits.maxContentItems(), 6);
    CHECK_EQ(limits.maxContentDepth(), 2);
    CHECK_EQ(limits.toString(), "ValueLimits{string=60, items=6, depth=2}");
}

TEST(limitStringLengthIsActuallyWired) {
    ValueLimits limits = ValueLimits::from(kLimitStringLength, 42, 99, 99);
    CHECK_EQ(limits.maxStringLength(), 42);
    CHECK_EQ(limits.maxContentItems(), ValueLimits::kUnlimited);
    CHECK_EQ(limits.maxContentDepth(), ValueLimits::kUnlimited);
}

TEST(limitContentGovernsItemsAndDepthButNotStrings) {
    ValueLimits limits = ValueLimits::from(kLimitContent, 42, 10, 3);
    CHECK_EQ(limits.maxStringLength(), ValueLimits::kUnlimited);
    CHECK_EQ(limits.maxContentItems(), 10);
    CHECK_EQ(limits.maxContentDepth(), 3);
}

TEST(unrelatedRestrictionLimitsNothing) {
    ValueLimits limits = ValueLimits::from(kNoVideo, 42, 10, 3);
    CHECK(limits.isUnrestricted());
}

TEST(zeroVehicleNumbersFallBackToConservative_neverUnlimited) {
    ValueLimits limits = ValueLimits::from(kLimitStringLength | kLimitContent, 0, -1, 0);
    CHECK_EQ(limits.maxStringLength(), 60);
    CHECK_EQ(limits.maxContentItems(), 6);
    CHECK_EQ(limits.maxContentDepth(), 2);
}

TEST(degenerateLimitsAreReachableForTests) {
    ValueLimits limits = ValueLimits::degenerateForTesting(0, 0, 0);
    CHECK_EQ(limits.maxStringLength(), 0);
    CHECK_EQ(limits.maxContentItems(), 0);
}

A2UI_TEST_MAIN()
