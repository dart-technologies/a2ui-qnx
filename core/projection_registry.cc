// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "projection_registry.h"
#include "runtime_key.h"

#include <algorithm>
#include <limits>

#include "bounded_json.h"

namespace a2ui {
namespace {

void mixByte(uint64_t& hash, uint8_t byte) {
    hash ^= byte;
    hash *= 0x100000001b3ULL;
}

void mixWord(uint64_t& hash, const uint64_t& word) {
    for (unsigned int i = 0; i < 8; ++i) {
        mixByte(hash, static_cast<uint8_t>((word >> (i * 8U)) & 0xffU));
    }
}

uint64_t finishTag(uint64_t hash, uint64_t id, std::string_view projection) {
    mixWord(hash, id);
    for (char c : projection) {
        mixByte(hash, static_cast<uint8_t>(c));
    }
    return hash;
}

}  // namespace

ProjectionRegistry::ProjectionRegistry(uint64_t salt, size_t capacity, size_t displays)
    : salt_(salt),
      capacity_(std::clamp(capacity, size_t{1}, kProjectionRegistryCapacity *
                                                       kProjectionRegistryDisplays)),
      displays_(std::clamp(displays, size_t{1}, std::min(kProjectionRegistryDisplays,
                               kProjectionRegistryCapacity * kProjectionRegistryDisplays /
                                   capacity_))) {}

ProjectionRegistry::ProjectionRegistry(const RuntimeKey& key, size_t capacity, size_t displays)
    : ProjectionRegistry(uint64_t{0}, capacity, displays) {
    key_ = &key;
}

uint64_t ProjectionRegistry::tagFor(uint64_t salt, uint64_t id, std::string_view projection) {
    uint64_t hash = 0xcbf29ce484222325ULL;
    mixWord(hash, salt);
    return finishTag(hash, id, projection);
}

uint64_t ProjectionRegistry::tagFor(uint64_t id, std::string_view projection) const {
    if (!key_) {
        return tagFor(salt_, id, projection);
    }
    uint64_t hash = 0xcbf29ce484222325ULL;
    for (auto byte : key_->bytes()) {
        mixByte(hash, byte);
    }
    return finishTag(hash, id, projection);
}

ProjectionToken ProjectionRegistry::issue(const std::string& display,
                                          std::string_view projection,
                                          std::optional<Binding> binding, bool trustedDisplay,
                                          bool protectedDisplay) {
    if (display.size() > JsonLimits{}.maxStringBytes) {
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
    ProjectionToken token{id, tagFor(id, projection)};
    auto& ids = part->second.ids;
    try {
        ids.push_back(id);
        try {
            entries_.emplace(id, Entry{token.tag, binding, part});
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
    return token;
}

ProjectionRegistry::Admit ProjectionRegistry::admit(ProjectionToken token,
                                                    std::string_view projection) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto entry = entries_.find(token.id);
    if (entry == entries_.end()) {
        return Admit::Unsigned;
    }
    if (token.tag != entry->second.tag || token.tag != tagFor(token.id, projection)) {
        return Admit::Tampered;
    }
    return Admit::Allow;
}

std::optional<std::string> ProjectionRegistry::displayFor(ProjectionToken token) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto entry = entries_.find(token.id);
    if (entry == entries_.end()) {
        return std::nullopt;
    }
    return entry->second.partition->first;
}

ProjectionRegistry::Admit ProjectionRegistry::admitBound(ProjectionToken token,
                                                         std::string_view projection,
                                                         Binding current) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = entries_.find(token.id);
    if (it == entries_.end()) {
        return Admit::Unsigned;
    }
    const auto& entry = it->second;
    if (token.tag != entry.tag || token.tag != tagFor(token.id, projection)) {
        return Admit::Tampered;
    }
    if (!entry.binding || token.id != entry.partition->second.ids.back() ||
        current.revision != entry.binding->revision ||
        current.timeNs < entry.binding->timeNs ||
        current.timeNs - entry.binding->timeNs >= kBoundTokenLifetimeNs) {
        return Admit::Superseded;
    }
    return Admit::Allow;
}

const char* ProjectionRegistry::reason(Admit admit) {
    switch (admit) {
        case Admit::Allow:
            return "allow";
        case Admit::Tampered:
            return "projection-tampered";
        case Admit::Unsigned:
            return "unsigned-projection";
        case Admit::Superseded:
            return "superseded-state";
    }
    return "unsigned-projection";
}

}  // namespace a2ui
