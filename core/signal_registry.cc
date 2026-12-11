// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_registry.h"

#include "value_limits.h"

namespace a2ui {

bool ResolvedSignals::sameEffectiveState(const ResolvedSignals& other) const {
    if (trustworthy != other.trustworthy) {
        return false;
    }
    if (!trustworthy) {
        return true;
    }
    if (mask != other.mask) {
        return false;
    }
    auto limitsA = ValueLimits::from(mask, maxString, maxItems, maxDepth);
    auto limitsB = ValueLimits::from(other.mask, other.maxString, other.maxItems, other.maxDepth);
    return limitsA.maxStringLength() == limitsB.maxStringLength() &&
           limitsA.maxContentItems() == limitsB.maxContentItems() &&
           limitsA.maxContentDepth() == limitsB.maxContentDepth();
}

const char* sourceName(RestrictionsSource source) {
    switch (source) {
        case RestrictionsSource::Delivered:
            return "delivered";
        case RestrictionsSource::NeverDelivered:
            return "never-delivered";
        case RestrictionsSource::Disconnected:
            return "disconnected";
        case RestrictionsSource::Demo:
            return "demo";
    }
    return "never-delivered";
}

void SignalRegistry::update(const std::string& display, int mask, RestrictionsSource source,
                            int maxString, int maxItems, int maxDepth, int64_t nowNs,
                            int64_t maxStalenessNs) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto [it, inserted] = entries_.try_emplace(display);
    Entry next{mask, source, maxString, maxItems, maxDepth, nowNs, maxStalenessNs};
    for (bool allowDemo : {false, true}) {
        // Compare at update time so a heartbeat after a freshness gap starts
        // a new generation even if nobody resolved the expired reading.
        if (inserted || !resolveEntry(it->second, nowNs, allowDemo)
                             .sameEffectiveState(resolveEntry(next, nowNs, allowDemo))) {
            nextGeneration_ += 2;
            next.generations[allowDemo] = nextGeneration_;
        } else {
            next.generations[allowDemo] = it->second.generations[allowDemo];
        }
    }
    it->second = next;
    // Bounded map: evict the stalest-updated display past capacity (O(n),
    // n <= 65, on the intake path only — resolve stays a lookup).
    while (entries_.size() > kSignalRegistryCapacity) {
        auto stalest = entries_.begin();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->second.updatedAtNs < stalest->second.updatedAtNs) {
                stalest = it;
            }
        }
        entries_.erase(stalest);
        // A missing display cannot regain a pre-eviction revision.
        nextGeneration_ += 2;
        missingGeneration_ = nextGeneration_;
    }
}

ResolvedSignals SignalRegistry::resolve(const std::string& display, int64_t nowNs,
                                        bool allowDemo) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(display);
    if (it == entries_.end()) {
        ResolvedSignals out;
        out.revision = missingGeneration_;
        return out;
    }
    return resolveEntry(it->second, nowNs, allowDemo);
}

ResolvedSignals SignalRegistry::resolveEntry(const Entry& entry, int64_t nowNs, bool allowDemo) {
    ResolvedSignals out;
    out.revision = entry.generations[allowDemo];
    int64_t effectiveStaleness =
        entry.maxStalenessNs > 0 ? entry.maxStalenessNs : kDefaultMaxStalenessNs;
    if (nowNs - entry.updatedAtNs > effectiveStaleness) {
        return out;
    }
    if (entry.source == RestrictionsSource::Demo && !allowDemo) {
        return out;
    }
    if (entry.source != RestrictionsSource::Delivered &&
        entry.source != RestrictionsSource::Demo) {
        return out;
    }
    // The odd revision is only live while this generation is trusted.
    ++out.revision;
    out.mask = entry.mask;
    out.trustworthy = true;
    out.maxString = entry.maxString;
    out.maxItems = entry.maxItems;
    out.maxDepth = entry.maxDepth;
    out.source = entry.source;
    return out;
}

}  // namespace a2ui
