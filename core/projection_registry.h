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
// guest cannot read or mint entries. The daemon must pass a per-boot random
// salt; tests and the demo use fixed salts (see kDemoSalt).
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

// Fixed salt for tests and the recorded demo. Production must pass a
// per-boot random value so guests cannot mint tags offline.
inline constexpr uint64_t kDemoSalt = 421;
// Cap on live entries: oldest evicted first, fail-closed on eviction.
inline constexpr size_t kProjectionRegistryCapacity = 64;

struct ProjectionToken {
    uint64_t id = 0;   // Monotonic per registry, 0 never issued.
    uint64_t tag = 0;  // FNV-1a over salt || id || projection bytes.
};

class ProjectionRegistry {
  public:
    explicit ProjectionRegistry(uint64_t salt, size_t capacity = kProjectionRegistryCapacity);

    // Issue a token for projection bytes the daemon just computed, filed
    // under display with the resolved restriction state. Entries live in
    // per-display partitions (capacity each), so one noisy display cannot
    // evict another's active tokens. Ids stay globally monotonic.
    ProjectionToken issue(const std::string& display, std::string_view projection, int mask,
                          bool trustworthy);

    enum class Admit { Allow, Unsigned, Tampered, Superseded };
    // Admit a (token, bytes) pair on the display path: pure
    // byte-authenticity (was this exact pair daemon-issued?).
    Admit admit(ProjectionToken token, std::string_view projection) const;

    // The display a token was issued for (nullopt when never issued).
    std::optional<std::string> displayFor(ProjectionToken token) const;

    // Bound admission: byte-authenticity PLUS replay resistance. Refuses
    // with Superseded when a newer token was issued for the display, or
    // when the display's current state is no longer covered by the issuance
    // state: Allow iff current is a subset-or-equal of issued (effective
    // masks; untrusted counts as 0x1ff). A pruned projection shown parked
    // stays allowed; a parked dialog replayed at speed does not.
    Admit admitBound(ProjectionToken token, std::string_view projection, int curMask,
                     bool curTrustworthy) const;

    static const char* reason(Admit admit);

    // Exposed for the demo tooling: the tag function, nothing else.
    static uint64_t tagFor(uint64_t salt, uint64_t id, std::string_view projection);

  private:
    struct Entry {
        uint64_t id = 0;
        uint64_t tag = 0;
        int mask = 0;
        bool trustworthy = false;
    };
    struct Partition {
        std::deque<Entry> entries;  // oldest first
        uint64_t maxIssuedId = 0;
    };

    uint64_t salt_;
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
