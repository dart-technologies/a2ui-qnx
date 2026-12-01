// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "signal_registry.h"

namespace a2ui {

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
    Entry& entry = entries_[display];
    entry.mask = mask;
    entry.source = source;
    entry.maxString = maxString;
    entry.maxItems = maxItems;
    entry.maxDepth = maxDepth;
    entry.updatedAtNs = nowNs;
    entry.maxStalenessNs = maxStalenessNs;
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
    }
}

ResolvedSignals SignalRegistry::resolve(const std::string& display, int64_t nowNs,
                                        bool allowDemo) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = entries_.find(display);
    if (it == entries_.end()) {
        return ResolvedSignals::neverDelivered();
    }
    const Entry& entry = it->second;
    int64_t effectiveStaleness =
        entry.maxStalenessNs > 0 ? entry.maxStalenessNs : kDefaultMaxStalenessNs;
    if (nowNs - entry.updatedAtNs > effectiveStaleness) {
        return ResolvedSignals::neverDelivered();
    }
    if (entry.source == RestrictionsSource::Demo && !allowDemo) {
        return ResolvedSignals::neverDelivered();
    }
    if (entry.source != RestrictionsSource::Delivered &&
        entry.source != RestrictionsSource::Demo) {
        return ResolvedSignals::neverDelivered();
    }
    ResolvedSignals out;
    out.mask = entry.mask;
    out.trustworthy = true;
    out.maxString = entry.maxString;
    out.maxItems = entry.maxItems;
    out.maxDepth = entry.maxDepth;
    out.source = entry.source;
    return out;
}

}  // namespace a2ui
