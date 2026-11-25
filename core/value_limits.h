// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Port of art.dart.a2ui.policy.A2uiValueLimits: the limits on values that a
// restriction reading implies — string length, item count, nesting depth.
// Separate from the restriction policy, which removes components; these rewrite
// content in place.

#include <limits>
#include <string>

namespace a2ui {

class ValueLimits {
 public:
    // No limit. Only reachable from a genuine unrestricted reading.
    static constexpr int kUnlimited = std::numeric_limits<int>::max();

    int maxStringLength() const { return maxStringLength_; }
    int maxContentItems() const { return maxContentItems_; }
    int maxContentDepth() const { return maxContentDepth_; }

    // True if nothing is limited.
    bool isUnrestricted() const {
        return maxStringLength_ == kUnlimited && maxContentItems_ == kUnlimited &&
               maxContentDepth_ == kUnlimited;
    }

    static ValueLimits unrestricted() { return ValueLimits(kUnlimited, kUnlimited, kUnlimited); }

    // The conservative limits to apply when no reading can be trusted, kept
    // apart from from(FULLY_RESTRICTED, ...) so the two can diverge.
    static ValueLimits failClosed();

    // Derives the limits from a live reading. Each applies only when its bit
    // is set: LIMIT_STRING_LENGTH for strings, LIMIT_CONTENT for item count
    // and depth.
    static ValueLimits from(int activeRestrictions, int vehicleMaxStringLength,
                            int vehicleMaxContentItems, int vehicleMaxContentDepth);

    // Degenerate limits, for tests only: sanitise makes a zero budget
    // unreachable through every public factory.
    static ValueLimits degenerateForTesting(int maxStringLength, int maxContentItems,
                                            int maxContentDepth) {
        return ValueLimits(maxStringLength, maxContentItems, maxContentDepth);
    }

    std::string toString() const;

 private:
    ValueLimits(int maxStringLength, int maxContentItems, int maxContentDepth)
        : maxStringLength_(maxStringLength),
          maxContentItems_(maxContentItems),
          maxContentDepth_(maxContentDepth) {}

    int maxStringLength_;
    int maxContentItems_;
    int maxContentDepth_;
};

}  // namespace a2ui
