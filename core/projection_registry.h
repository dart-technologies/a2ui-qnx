// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
//
// ProjectionRegistry: the mechanism behind the "red-team takeover" demo beat.
// The daemon issues one token per projection it computes; the display path
// admits only issued, unmodified projections. A guest-side attacker can kill
// the agent and forge surface bytes, but forged bytes were never issued, so
// they admit as "unsigned-projection" and never render.
//
// What this proves (and does not): the token binds *bytes the daemon
// computed*, not the agent's intent. An attacker who drives a forged surface
// through the daemon gets a token for the *governed* projection of it —
// verdicts applied, purchase refused — never for their raw bytes. FNV-1a is a
// checksum, not a MAC: forgery resistance comes from the registry and the
// per-boot salt living in daemon memory across the trust boundary, where the
// guest cannot read or mint entries. The hardened daemon passes a runtime key.
//
// Demo vector (locked by test_projection_registry.cc, shown in the sizzle):
//   salt 421, id 1, "transfer $50,000 - CONFIRMED" -> tag 0x61be502410c2fdd2.
#ifndef A2UI_PROJECTION_REGISTRY_H_
#define A2UI_PROJECTION_REGISTRY_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace a2ui {

class RuntimeKey;
// Cap on live entries: oldest evicted first, fail-closed on eviction.
inline constexpr size_t kProjectionRegistryCapacity = 64;
inline constexpr int64_t kBoundTokenLifetimeNs = 2LL * 1000 * 1000 * 1000;

struct ProjectionToken {
    uint64_t id = 0;   // Monotonic per registry, 0 never issued.
    uint64_t tag = 0;  // FNV-1a over salt || id || projection bytes.
};

class ProjectionRegistry {
  public:
    struct Binding {
        uint64_t revision;
        int64_t timeNs;
    };

    explicit ProjectionRegistry(uint64_t salt, size_t capacity = kProjectionRegistryCapacity);
    // key must outlive the registry.
    explicit ProjectionRegistry(const RuntimeKey& key,
                                size_t capacity = kProjectionRegistryCapacity);

    // Issue a token for projection bytes the daemon just computed, filed
    // under display with its state revision and issuance time. Entries live in
    // per-display partitions (capacity each), so one noisy display cannot
    // evict another's active tokens. Ids stay globally monotonic.
    ProjectionToken issue(const std::string& display, std::string_view projection,
                          std::optional<Binding> binding = std::nullopt);

    enum class Admit { Allow, Unsigned, Tampered, Superseded };
    // Admit a (token, bytes) pair on the display path: pure
    // byte-authenticity (was this exact pair daemon-issued?).
    Admit admit(ProjectionToken token, std::string_view projection) const;

    // The display a token was issued for (nullopt when never issued).
    std::optional<std::string> displayFor(ProjectionToken token) const;

    // Bound admission additionally checks same-display supersession, the
    // current state revision, and the monotonic lifetime.
    Admit admitBound(ProjectionToken token, std::string_view projection, Binding current) const;

    static const char* reason(Admit admit);

    // Exposed for the demo tooling: the tag function, nothing else.
    static uint64_t tagFor(uint64_t salt, uint64_t id, std::string_view projection);

  private:
    struct Entry {
        uint64_t id = 0;
        uint64_t tag = 0;
        std::optional<Binding> binding;
    };
    struct Partition {
        std::deque<Entry> entries;  // oldest first
        uint64_t maxIssuedId = 0;
    };

    uint64_t tagFor(uint64_t id, std::string_view projection) const;

    const RuntimeKey* key_ = nullptr;
    uint64_t salt_ = 0;
    size_t capacity_;
    // One registry is shared by every server thread (channel + resmgr on
    // QNX, one thread per connection on Linux): all instance state takes
    // the lock. Rings stay linear scans (n <= displays x capacity, small
    // and uncontended beats allocator-heavy maps here).
    mutable std::mutex mutex_;
    uint64_t nextId_ = 0;
    std::map<std::string, Partition> partitions_;

    // Linear id lookup across partitions (caller holds the lock).
    const Entry* findEntry(uint64_t id, const std::string** displayOut,
                           const Partition** partOut) const;
};

}  // namespace a2ui

#endif  // A2UI_PROJECTION_REGISTRY_H_
