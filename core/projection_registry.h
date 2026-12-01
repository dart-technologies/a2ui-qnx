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
#include <mutex>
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

    // Issue a token for projection bytes the daemon just computed.
    ProjectionToken issue(std::string_view projection);

    enum class Admit { Allow, Unsigned, Tampered };
    // Admit a (token, bytes) pair on the display path.
    Admit admit(ProjectionToken token, std::string_view projection) const;

    static const char* reason(Admit admit);

    // Exposed for the demo tooling: the tag function, nothing else.
    static uint64_t tagFor(uint64_t salt, uint64_t id, std::string_view projection);

  private:
    uint64_t salt_;
    size_t capacity_;
    // One registry is shared by every server thread (channel + resmgr on
    // QNX, one thread per connection on Linux): all instance state takes
    // the lock. The ring stays a linear scan (n <= capacity, small and
    // uncontended beats an allocator-heavy map here).
    mutable std::mutex mutex_;
    uint64_t nextId_ = 0;
    std::deque<std::pair<uint64_t, uint64_t>> entries_;  // (id, tag), oldest first.
};

}  // namespace a2ui

#endif  // A2UI_PROJECTION_REGISTRY_H_
