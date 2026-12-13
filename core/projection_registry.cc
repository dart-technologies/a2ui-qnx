// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "projection_registry.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <limits>

#include "bounded_json.h"
#include "monocypher.h"

namespace a2ui {
namespace {

constexpr std::string_view kAdmitDomain = "a2ui.admit.v2";
constexpr std::string_view kActionDomain = "a2ui.action.v2";
constexpr std::string_view kNonceDomain = "a2ui.nonce.v2";
constexpr char kHexDigits[] = "0123456789abcdef";
constexpr size_t kMaxDisplayBytes = JsonLimits{}.maxStringBytes;
constexpr size_t kMaxProjectionBytes = JsonLimits{}.maxStringBytes;

void encodeU32LE(uint32_t value, uint8_t out[4]) {
    out[0] = static_cast<uint8_t>(value & 0xffu);
    out[1] = static_cast<uint8_t>((value >> 8) & 0xffu);
    out[2] = static_cast<uint8_t>((value >> 16) & 0xffu);
    out[3] = static_cast<uint8_t>((value >> 24) & 0xffu);
}

void encodeU64LE(uint64_t value, uint8_t out[8]) {
    for (size_t i = 0; i < 8; ++i) {
        out[i] = static_cast<uint8_t>((value >> (i * 8)) & 0xffu);
    }
}

void updateU32(crypto_blake2b_ctx* ctx, uint32_t value) {
    uint8_t buf[4];
    encodeU32LE(value, buf);
    crypto_blake2b_update(ctx, buf, sizeof(buf));
}

void updateU64(crypto_blake2b_ctx* ctx, uint64_t value) {
    uint8_t buf[8];
    encodeU64LE(value, buf);
    crypto_blake2b_update(ctx, buf, sizeof(buf));
}

void updateBytes(crypto_blake2b_ctx* ctx, std::string_view bytes) {
    updateU32(ctx, static_cast<uint32_t>(bytes.size()));
    if (!bytes.empty()) {
        crypto_blake2b_update(ctx, reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    }
}

void updateBinding(crypto_blake2b_ctx* ctx,
                   const std::optional<ProjectionRegistry::Binding>& binding) {
    if (binding.has_value()) {
        const uint8_t flag = 1;
        crypto_blake2b_update(ctx, &flag, 1);
        updateU64(ctx, binding->revision);
        updateU64(ctx, static_cast<uint64_t>(binding->timeNs));
    } else {
        const uint8_t flag = 0;
        crypto_blake2b_update(ctx, &flag, 1);
    }
}

std::string bytesToHex(const uint8_t* data, size_t size) {
    std::string out;
    out.reserve(size * 2);
    for (size_t i = 0; i < size; ++i) {
        out.push_back(kHexDigits[(data[i] >> 4) & 0x0fu]);
        out.push_back(kHexDigits[data[i] & 0x0fu]);
    }
    return out;
}

bool parseLowerHex(std::string_view hex, uint8_t* out, size_t outSize) {
    if (hex.size() != outSize * 2) {
        return false;
    }
    for (size_t i = 0; i < outSize; ++i) {
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return 10 + (c - 'a');
            }
            return -1;
        };
        int hi = nibble(hex[i * 2]);
        int lo = nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

ActionNonce deriveActionNonce(const AdmissionKey& key, uint64_t id, std::string_view display,
                              std::string_view action) {
    crypto_blake2b_ctx ctx;
    crypto_blake2b_keyed_init(&ctx, kActionNonceBytes, key.data(), key.size());
    updateBytes(&ctx, kNonceDomain);
    updateU64(&ctx, id);
    updateBytes(&ctx, display);
    updateBytes(&ctx, action);
    ActionNonce nonce{};
    crypto_blake2b_final(&ctx, nonce.data());
    crypto_wipe(&ctx, sizeof(ctx));
    return nonce;
}

size_t clampCapacity(size_t capacity) {
    return std::clamp(capacity, size_t{1},
                      kProjectionRegistryCapacity * kProjectionRegistryDisplays);
}

size_t clampDisplays(size_t capacity, size_t displays) {
    const size_t clampedCap = clampCapacity(capacity);
    return std::clamp(
        displays, size_t{1},
        std::min(kProjectionRegistryDisplays,
                 kProjectionRegistryCapacity * kProjectionRegistryDisplays / clampedCap));
}

}  // namespace

std::string tagToHex(const AdmissionTag& tag) {
    return bytesToHex(tag.data(), tag.size());
}

bool parseTagHex(std::string_view hex, AdmissionTag& out) {
    return parseLowerHex(hex, out.data(), out.size());
}

std::string nonceToHex(const ActionNonce& nonce) {
    return bytesToHex(nonce.data(), nonce.size());
}

bool parseNonceHex(std::string_view hex, ActionNonce& out) {
    return parseLowerHex(hex, out.data(), out.size());
}

void wipeKey(AdmissionKey& key) {
    crypto_wipe(key.data(), key.size());
}

ProjectionRegistry::ProjectionRegistry(const RuntimeKey& key, size_t capacity, size_t displays)
    : runtimeKey_(&key),
      capacity_(clampCapacity(capacity)),
      displays_(clampDisplays(capacity, displays)) {}

ProjectionRegistry::ProjectionRegistry(const AdmissionKey& key, size_t capacity, size_t displays)
    : ownedKey_(key),
      capacity_(clampCapacity(capacity)),
      displays_(clampDisplays(capacity, displays)) {}

ProjectionRegistry::~ProjectionRegistry() {
    wipeKey(ownedKey_);
}

const AdmissionKey& ProjectionRegistry::activeKey() const noexcept {
    return runtimeKey_ != nullptr ? runtimeKey_->bytes() : ownedKey_;
}

AdmissionTag ProjectionRegistry::computeProjectionTag(const AdmissionKey& key, uint32_t version,
                                                      uint64_t id, std::string_view display,
                                                      const std::optional<Binding>& binding,
                                                      std::string_view projection) {
    crypto_blake2b_ctx ctx;
    crypto_blake2b_keyed_init(&ctx, kAdmissionTagBytes, key.data(), key.size());
    updateBytes(&ctx, kAdmitDomain);
    updateU32(&ctx, version);
    updateU64(&ctx, id);
    updateBytes(&ctx, display);
    updateBinding(&ctx, binding);
    updateBytes(&ctx, projection);
    AdmissionTag tag{};
    crypto_blake2b_final(&ctx, tag.data());
    crypto_wipe(&ctx, sizeof(ctx));
    return tag;
}

AdmissionTag ProjectionRegistry::computeActionTag(
    const AdmissionKey& key, uint32_t version, uint64_t id, const ActionNonce& nonce,
    std::string_view display, std::string_view action, std::string_view actionClass,
    std::string_view decision, const std::optional<Binding>& binding) {
    crypto_blake2b_ctx ctx;
    crypto_blake2b_keyed_init(&ctx, kAdmissionTagBytes, key.data(), key.size());
    updateBytes(&ctx, kActionDomain);
    updateU32(&ctx, version);
    updateU64(&ctx, id);
    crypto_blake2b_update(&ctx, nonce.data(), nonce.size());
    updateBytes(&ctx, display);
    updateBytes(&ctx, action);
    updateBytes(&ctx, actionClass);
    updateBytes(&ctx, decision);
    updateBinding(&ctx, binding);
    AdmissionTag tag{};
    crypto_blake2b_final(&ctx, tag.data());
    crypto_wipe(&ctx, sizeof(ctx));
    return tag;
}

ProjectionToken ProjectionRegistry::issue(const std::string& display, std::string_view projection,
                                          std::optional<Binding> binding, bool trustedDisplay,
                                          bool protectedDisplay) {
    if (display.size() > kMaxDisplayBytes || projection.size() > kMaxProjectionBytes) {
        return {};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (nextId_ == std::numeric_limits<uint64_t>::max()) {
        return {};
    }
    auto part = partitions_.find(display);
    if (part == partitions_.end()) {
        if (partitions_.size() == displays_) {
            auto victim = partitions_.end();
            for (auto it = partitions_.begin(); it != partitions_.end(); ++it) {
                if (it->second.reserved) {
                    continue;
                }
                if (it->second.trusted && !trustedDisplay && !protectedDisplay) {
                    continue;
                }
                if (victim == partitions_.end() ||
                    (victim->second.trusted && !it->second.trusted) ||
                    (victim->second.trusted == it->second.trusted &&
                     it->second.ids.back() < victim->second.ids.back())) {
                    victim = it;
                }
            }
            if (victim == partitions_.end()) {
                return {};
            }
            for (auto id : victim->second.ids) {
                entries_.erase(id);
            }
            partitions_.erase(victim);
        }
        part = partitions_.try_emplace(display).first;
    }
    const uint64_t id = ++nextId_;  // 0 stays reserved.
    AdmissionTag tag =
        computeProjectionTag(activeKey(), kTokenVersion, id, display, binding, projection);
    auto& ids = part->second.ids;
    try {
        ids.push_back(id);
        try {
            entries_.emplace(id, Entry{tag, binding, part});
        } catch (...) {
            ids.pop_back();
            throw;
        }
    } catch (...) {
        if (ids.empty()) {
            partitions_.erase(part);
        }
        throw;
    }
    if (ids.size() > capacity_) {
        entries_.erase(ids.front());
        ids.pop_front();
    }
    part->second.trusted = trustedDisplay;
    part->second.reserved = protectedDisplay;
    return ProjectionToken{kTokenVersion, id, tag};
}

ProjectionRegistry::Admit ProjectionRegistry::admit(
    const ProjectionToken& token, std::string_view projection,
    std::optional<std::string_view> expectedDisplay) const {
    if (token.id == 0) {
        return Admit::Unsigned;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(token.id);
    if (it == entries_.end()) {
        return Admit::Unsigned;
    }
    const Entry& entry = it->second;
    const std::string& display = entry.partition->first;
    std::string_view authDisplay = expectedDisplay.value_or(display);
    AdmissionTag expected = computeProjectionTag(activeKey(), token.version, token.id, authDisplay,
                                                 entry.binding, projection);
    int diff = (token.version != kTokenVersion ? 1 : 0) |
               (expectedDisplay.has_value() && *expectedDisplay != display ? 1 : 0) |
               crypto_verify32(token.tag.data(), entry.tag.data()) |
               crypto_verify32(entry.tag.data(), expected.data());
    return diff == 0 ? Admit::Allow : Admit::Tampered;
}

std::optional<std::string> ProjectionRegistry::displayFor(const ProjectionToken& token) const {
    if (token.id == 0) {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(token.id);
    if (it == entries_.end()) {
        return std::nullopt;
    }
    return it->second.partition->first;
}

ProjectionRegistry::Admit ProjectionRegistry::admitBound(
    const ProjectionToken& token, std::string_view projection, Binding current,
    std::optional<std::string_view> expectedDisplay) const {
    if (token.id == 0) {
        return Admit::Unsigned;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(token.id);
    if (it == entries_.end()) {
        return Admit::Unsigned;
    }
    const Entry& entry = it->second;
    const std::string& display = entry.partition->first;
    std::string_view authDisplay = expectedDisplay.value_or(display);
    AdmissionTag expected = computeProjectionTag(activeKey(), token.version, token.id, authDisplay,
                                                 entry.binding, projection);
    int diff = (token.version != kTokenVersion ? 1 : 0) |
               (expectedDisplay.has_value() && *expectedDisplay != display ? 1 : 0) |
               crypto_verify32(token.tag.data(), entry.tag.data()) |
               crypto_verify32(entry.tag.data(), expected.data());
    if (diff != 0) {
        return Admit::Tampered;
    }
    if (!entry.binding || token.id != entry.partition->second.ids.back() ||
        entry.binding->revision != current.revision || current.timeNs < entry.binding->timeNs ||
        current.timeNs - entry.binding->timeNs >= kBoundTokenLifetimeNs) {
        return Admit::Superseded;
    }
    return Admit::Allow;
}

const char* ProjectionRegistry::reason(Admit admit) {
    switch (admit) {
        case Admit::Allow:
            return "allow";
        case Admit::Unsigned:
            return "unsigned-projection";
        case Admit::Tampered:
            return "projection-tampered";
        case Admit::Superseded:
            return "superseded-state";
    }
    return "unsigned-projection";
}

ActionToken ProjectionRegistry::issueAction(const std::string& display, std::string_view action,
                                            std::string_view actionClass,
                                            std::string_view decision,
                                            std::optional<Binding> binding,
                                            ActionExecutor executor) {
    if (display.size() > kMaxDisplayBytes) {
        return {};
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const AdmissionKey& key = activeKey();
    uint64_t id = ++nextActionId_;
    ActionNonce nonce = deriveActionNonce(key, id, display, action);
    AdmissionTag tag = computeActionTag(key, kTokenVersion, id, nonce, display, action, actionClass,
                                        decision, binding);
    while (actionEntries_.size() >= capacity_) {
        actionIndex_.erase(actionEntries_.front().id);
        actionEntries_.pop_front();
    }
    actionEntries_.push_back(ActionEntry{id, display, std::string(action),
                                         std::string(actionClass), std::string(decision), nonce,
                                         tag, binding, executor, false});
    auto it = std::prev(actionEntries_.end());
    actionIndex_[id] = it;
    return ActionToken{kTokenVersion, id, nonce, tag};
}

ProjectionRegistry::ActionAuth ProjectionRegistry::consumeAction(
    const ActionToken& token, std::string_view display, std::string_view action,
    std::optional<Binding> current, bool confirmed, ActionExecutor executor) {
    if (token.id == 0) {
        return ActionAuth::Unsigned;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = actionIndex_.find(token.id);
    if (it == actionIndex_.end()) {
        return ActionAuth::Unsigned;
    }
    ActionEntry& entry = *it->second;
    AdmissionTag expected =
        computeActionTag(activeKey(), token.version, token.id, token.nonce, display, action,
                         entry.actionClass, entry.decision, entry.binding);
    int diff = (token.version != kTokenVersion ? 1 : 0) |
               (display != entry.display ? 1 : 0) | (action != entry.action ? 1 : 0) |
               crypto_verify16(token.nonce.data(), entry.nonce.data()) |
               crypto_verify32(token.tag.data(), entry.tag.data()) |
               crypto_verify32(entry.tag.data(), expected.data());
    if (diff != 0) {
        return ActionAuth::Tampered;
    }
    if (current.has_value()) {
        if (!entry.binding || entry.binding->revision != current->revision ||
            current->timeNs < entry.binding->timeNs ||
            current->timeNs - entry.binding->timeNs >= kBoundTokenLifetimeNs) {
            return ActionAuth::Superseded;
        }
    }
    if (entry.executor != executor) {
        return ActionAuth::WrongExecutor;
    }
    if (entry.consumed) {
        return ActionAuth::Duplicate;
    }
    if (entry.decision == "CONFIRM" && !confirmed) {
        return ActionAuth::ConfirmationRequired;
    }
    entry.consumed = true;
    return ActionAuth::Allow;
}

size_t ProjectionRegistry::actionEntryCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return actionEntries_.size();
}

const char* ProjectionRegistry::actionReason(ActionAuth auth) {
    switch (auth) {
        case ActionAuth::Allow:
            return "allow";
        case ActionAuth::Unsigned:
            return "unsigned-action";
        case ActionAuth::Tampered:
            return "action-tampered";
        case ActionAuth::Superseded:
            return "superseded-state";
        case ActionAuth::Duplicate:
            return "duplicate-action";
        case ActionAuth::ConfirmationRequired:
            return "confirmation-required";
        case ActionAuth::WrongExecutor:
            return "wrong-executor";
    }
    return "unsigned-action";
}

}  // namespace a2ui
