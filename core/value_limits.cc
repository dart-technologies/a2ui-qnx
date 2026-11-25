// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "value_limits.h"

#include <sstream>

#include "restriction_policy.h"

namespace a2ui {
namespace {

// Fail-closed limits: deliberately tighter than common AAOS configuration,
// because only too-loose is a safety defect.
constexpr int kFailClosedStringLength = 60;
constexpr int kFailClosedContentItems = 6;
constexpr int kFailClosedContentDepth = 2;

// A set bit with no usable number (0 or negative) falls back to the
// conservative value, never to unlimited, which would honour the restriction
// by ignoring it.
int sanitise(int vehicleValue, int conservativeFallback) {
    return vehicleValue > 0 ? vehicleValue : conservativeFallback;
}

bool isSet(int active, int flag) {
    return (active & flag) != 0;
}

}  // namespace

ValueLimits ValueLimits::failClosed() {
    return ValueLimits(kFailClosedStringLength, kFailClosedContentItems, kFailClosedContentDepth);
}

ValueLimits ValueLimits::from(int activeRestrictions, int vehicleMaxStringLength,
                              int vehicleMaxContentItems, int vehicleMaxContentDepth) {
    bool limitStrings = isSet(activeRestrictions, kLimitStringLength);
    bool limitContent = isSet(activeRestrictions, kLimitContent);
    return ValueLimits(limitStrings ? sanitise(vehicleMaxStringLength, kFailClosedStringLength)
                                    : kUnlimited,
                       limitContent ? sanitise(vehicleMaxContentItems, kFailClosedContentItems)
                                    : kUnlimited,
                       limitContent ? sanitise(vehicleMaxContentDepth, kFailClosedContentDepth)
                                    : kUnlimited);
}

std::string ValueLimits::toString() const {
    auto describe = [](int v) { return v == kUnlimited ? "unlimited" : std::to_string(v); };
    std::ostringstream out;
    out << "ValueLimits{string=" << describe(maxStringLength_) << ", items="
        << describe(maxContentItems_) << ", depth=" << describe(maxContentDepth_) << '}';
    return out.str();
}

}  // namespace a2ui
