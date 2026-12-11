// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// QNX-side vehicle-signal authority. The untrusted guest NEVER delivers
// restriction state: trusted signal adapters (CAN/PPS/vSOMEIP, or the demo
// signal seam) post readings here, and the endpoint resolves snapshots from
// this registry. Unknown, expired, or non-demo readings fail closed.
// Portable (mutex + integers only): no QNX headers, fully host-testable.
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>

namespace a2ui {

// Readings without an explicit maxStalenessNs expire after this: a dead
// bridge must fail closed within seconds, not stay trusted forever. Bridges
// refresh every 5 s, so 30 s never flaps a live signal.
inline constexpr int64_t kDefaultMaxStalenessNs = 30LL * 1000 * 1000 * 1000;
// Cap on tracked displays: the stalest-updated entry evicts first,
// fail-closed on eviction. Bounds a hostile same-user poster's memory.
inline constexpr size_t kSignalRegistryCapacity = 64;

enum class RestrictionsSource {
    Delivered,       // fresh trusted reading
    NeverDelivered,  // no reading yet (default)
    Disconnected,    // signal explicitly lost
    Demo,            // demo/scripted reading (gated by allowDemoSignals)
};

struct ResolvedSignals {
    int mask = 0x1ff;
    bool trustworthy = false;
    int maxString = 0;
    int maxItems = 0;
    int maxDepth = 0;
    RestrictionsSource source = RestrictionsSource::NeverDelivered;
    uint64_t revision = 0;

    static ResolvedSignals neverDelivered() { return ResolvedSignals(); }
    bool sameEffectiveState(const ResolvedSignals& other) const;
};

class SignalRegistry {
  public:
    // Record a trusted reading. maxStalenessNs == 0 takes the 30 s default
    // (kDefaultMaxStalenessNs); there is no never-expires reading.
    void update(const std::string& display, int mask, RestrictionsSource source,
                int maxString, int maxItems, int maxDepth, int64_t nowNs,
                int64_t maxStalenessNs = 0);

    // Resolve the effective reading: unknown displays, expired readings, and
    // Demo readings without allowDemo all resolve fail-closed (mask 0x1ff,
    // untrustworthy). A single locked read, so mask/source/limits can never
    // mix two different updates (the TOCTOU the upstream hosts risk).
    ResolvedSignals resolve(const std::string& display, int64_t nowNs, bool allowDemo) const;

  private:
    struct Entry {
        int mask = 0x1ff;
        RestrictionsSource source = RestrictionsSource::NeverDelivered;
        int maxString = 0;
        int maxItems = 0;
        int maxDepth = 0;
        int64_t updatedAtNs = 0;
        int64_t maxStalenessNs = 0;
        uint64_t generations[2] = {};
    };

    static ResolvedSignals resolveEntry(const Entry& entry, int64_t nowNs, bool allowDemo);

    mutable std::mutex mutex_;
    std::map<std::string, Entry> entries_;
    uint64_t nextGeneration_ = 0;
    uint64_t missingGeneration_ = 0;
};

const char* sourceName(RestrictionsSource source);

}  // namespace a2ui
