// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Cryptographic projection-admission & action-authorization registry (v2).
// Replaces FNV-1a with keyed BLAKE2b-256 (Monocypher 4.0.2):
//   - 256-bit key (RuntimeKey::generate() in production daemons, wiped on teardown)
//   - 256-bit authentication tag (32 bytes, 64 lowercase hex chars on wire)
//   - Constant-time verification via crypto_verify32 / crypto_verify16
//   - Explicit protocol version (v = 2), domain separation, length-prefixed encoding
//   - Bounded per-display projection partitions with trusted/reserved eviction isolation
//   - Separate single-use action tokens with globally bounded O(1) action state
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "runtime_key.h"

namespace a2ui {

inline constexpr uint32_t kTokenVersion = 2;
inline constexpr size_t kAdmissionKeyBytes = 32;
inline constexpr size_t kAdmissionTagBytes = 32;
inline constexpr size_t kActionNonceBytes = 16;

// Cap on live entries per display, max live displays, and global live action tokens:
// oldest evicted first, fail-closed on eviction.
inline constexpr size_t kProjectionRegistryCapacity = 64;
inline constexpr size_t kProjectionRegistryDisplays = 128;
inline constexpr size_t kActionRegistryCapacity = 64;
inline constexpr int64_t kBoundTokenLifetimeNs = 2LL * 1000 * 1000 * 1000;

using AdmissionKey = std::array<uint8_t, kAdmissionKeyBytes>;
using AdmissionTag = std::array<uint8_t, kAdmissionTagBytes>;
using ActionNonce = std::array<uint8_t, kActionNonceBytes>;

static_assert(kAdmissionKeyBytes == RuntimeKey::kSize,
              "AdmissionKey and RuntimeKey must share 256-bit size");

struct ProjectionToken {
    uint32_t version = kTokenVersion;
    uint64_t id = 0;
    AdmissionTag tag{};
};

struct ActionToken {
    uint32_t version = kTokenVersion;
    uint64_t id = 0;
    ActionNonce nonce{};
    AdmissionTag tag{};
};

// Lowercase hex codecs. Parsers accept exact length lowercase hex only.
std::string tagToHex(const AdmissionTag& tag);
bool parseTagHex(std::string_view hex, AdmissionTag& out);
std::string nonceToHex(const ActionNonce& nonce);
bool parseNonceHex(std::string_view hex, ActionNonce& out);
void wipeKey(AdmissionKey& key);

class ProjectionRegistry {
  public:
    struct Binding {
        uint64_t revision;
        int64_t timeNs;
    };

    // Trusted runtime-entropy key constructor (production daemons).
    // `key` must outlive the registry; key bytes are never copied.
    explicit ProjectionRegistry(const RuntimeKey& key,
                                size_t capacity = kProjectionRegistryCapacity,
                                size_t displays = kProjectionRegistryDisplays);

    // Explicit 256-bit key constructor (deterministic KAT/unit tests).
    // Copied key material is wiped in ~ProjectionRegistry().
    explicit ProjectionRegistry(const AdmissionKey& key,
                                size_t capacity = kProjectionRegistryCapacity,
                                size_t displays = kProjectionRegistryDisplays);

    ~ProjectionRegistry();

    ProjectionRegistry(const ProjectionRegistry&) = delete;
    ProjectionRegistry& operator=(const ProjectionRegistry&) = delete;

    // Issue a v2 projection token filed under display with its optional state
    // binding. Entries live in bounded per-display partitions. On saturation,
    // evicts the least recently issued eligible partition; a drive with no
    // eligible victim returns an unsigned token (id == 0). Untrusted displays
    // cannot evict trusted ones, and reserved displays are never evicted.
    // A display or projection above the admit wire string limit also returns id 0.
    ProjectionToken issue(const std::string& display, std::string_view projection,
                          std::optional<Binding> binding = std::nullopt,
                          bool trustedDisplay = false, bool protectedDisplay = false);

    enum class Admit { Allow, Unsigned, Tampered, Superseded };

    // Pure byte-authenticity admission (unbound mode; disabled under A2UI_HARDENED_PROFILE).
    Admit admit(const ProjectionToken& token, std::string_view projection,
                std::optional<std::string_view> expectedDisplay = std::nullopt) const;

    // State-bound admission (mandatory in A2UI_HARDENED_PROFILE): checks v2 MAC,
    // display match, latest-issued per display, revision match, and 2s lifetime.
    Admit admitBound(const ProjectionToken& token, std::string_view projection, Binding current,
                     std::optional<std::string_view> expectedDisplay = std::nullopt) const;

    // Display under which token.id was issued, or nullopt if unknown/evicted.
    std::optional<std::string> displayFor(const ProjectionToken& token) const;

    static const char* reason(Admit admit);

    // Separate single-use authorization for consequential actions (`invoke` -> `execute`).
    enum class ActionAuth {
        Allow,
        Unsigned,
        Tampered,
        Superseded,
        Duplicate,
        ConfirmationRequired,
        WrongExecutor,
    };
    enum class ActionExecutor { Guest, TrustedVoice };

    // Returns id 0 if the display exceeds the execute wire string limit.
    ActionToken issueAction(const std::string& display, std::string_view action,
                            std::string_view actionClass, std::string_view decision,
                            std::optional<Binding> binding = std::nullopt,
                            ActionExecutor executor = ActionExecutor::Guest);

    // Verify and consume a single-use action token. `confirmed` must be supplied
    // only by a trusted confirmer path with confirmation evidence; untrusted
    // guest `execute` requests always pass false, so `CONFIRM` actions return
    // ConfirmationRequired rather than Allow. The executor comes from the
    // transport, not the request, and must match the token's issuance path.
    ActionAuth consumeAction(const ActionToken& token, std::string_view display,
                             std::string_view action,
                             std::optional<Binding> current = std::nullopt,
                             bool confirmed = false,
                             ActionExecutor executor = ActionExecutor::Guest);

    // Current number of live action entries across all displays (bounded by global cap).
    size_t actionEntryCount() const;

    static const char* actionReason(ActionAuth auth);

    // Pure MAC computation helpers exposed for independent KAT verification.
    static AdmissionTag computeProjectionTag(const AdmissionKey& key, uint32_t version, uint64_t id,
                                             std::string_view display,
                                             const std::optional<Binding>& binding,
                                             std::string_view projection);

    static AdmissionTag computeActionTag(const AdmissionKey& key, uint32_t version, uint64_t id,
                                         const ActionNonce& nonce, std::string_view display,
                                         std::string_view action, std::string_view actionClass,
                                         std::string_view decision,
                                         const std::optional<Binding>& binding);

  private:
    struct Partition {
        std::deque<uint64_t> ids;  // oldest first
        bool trusted = false;
        bool reserved = false;
    };
    using Partitions = std::map<std::string, Partition>;

    struct Entry {
        AdmissionTag tag{};
        std::optional<Binding> binding;
        Partitions::iterator partition;
    };

    struct ActionEntry {
        uint64_t id = 0;
        std::string display;
        std::string action;
        std::string actionClass;
        std::string decision;
        ActionNonce nonce{};
        AdmissionTag tag{};
        std::optional<Binding> binding;
        ActionExecutor executor = ActionExecutor::Guest;
        bool consumed = false;
    };

    const AdmissionKey& activeKey() const noexcept;

    const RuntimeKey* runtimeKey_ = nullptr;
    AdmissionKey ownedKey_{};
    size_t capacity_;
    size_t displays_;
    mutable std::mutex mutex_;
    uint64_t nextId_ = 0;
    uint64_t nextActionId_ = 0;
    Partitions partitions_;
    std::map<uint64_t, Entry> entries_;
    // Globally bounded FIFO + O(1) ID index for action tokens (prevents
    // unbounded state growth across attacker-chosen display names).
    std::list<ActionEntry> actionEntries_;
    std::unordered_map<uint64_t, std::list<ActionEntry>::iterator> actionIndex_;
};

}  // namespace a2ui
