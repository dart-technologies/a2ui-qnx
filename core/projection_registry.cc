// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "projection_registry.h"
#include "runtime_key.h"

namespace a2ui {
namespace {

void mixByte(uint64_t& hash, uint8_t byte) {
    hash ^= byte;
    hash *= 0x100000001b3ULL;
}

void mixWord(uint64_t& hash, const uint64_t& word) {
    for (int i = 0; i < 8; ++i) {
        mixByte(hash, static_cast<uint8_t>((word >> (i * 8)) & 0xff));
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

ProjectionRegistry::ProjectionRegistry(uint64_t salt, size_t capacity)
    : salt_(salt), capacity_(capacity == 0 ? 1 : capacity) {}

ProjectionRegistry::ProjectionRegistry(const RuntimeKey& key, size_t capacity)
    : key_(&key), capacity_(capacity == 0 ? 1 : capacity) {}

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
                                          std::optional<Binding> binding) {
    std::lock_guard<std::mutex> lock(mutex_);
    ProjectionToken token;
    token.id = ++nextId_;  // 0 stays reserved: default tokens never admit.
    token.tag = tagFor(token.id, projection);
    Partition& partition = partitions_[display];
    partition.entries.push_back(Entry{token.id, token.tag, binding});
    while (partition.entries.size() > capacity_) {
        partition.entries.pop_front();
    }
    partition.maxIssuedId = token.id;
    return token;
}

const ProjectionRegistry::Entry* ProjectionRegistry::findEntry(
    uint64_t id, const std::string** displayOut, const Partition** partOut) const {
    for (const auto& [display, partition] : partitions_) {
        for (const auto& entry : partition.entries) {
            if (entry.id == id) {
                if (displayOut != nullptr) {
                    *displayOut = &display;
                }
                if (partOut != nullptr) {
                    *partOut = &partition;
                }
                return &entry;
            }
        }
    }
    return nullptr;
}

ProjectionRegistry::Admit ProjectionRegistry::admit(ProjectionToken token,
                                                    std::string_view projection) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Entry* entry = findEntry(token.id, nullptr, nullptr);
    if (entry == nullptr) {
        return Admit::Unsigned;
    }
    if (token.tag != entry->tag || entry->tag != tagFor(token.id, projection)) {
        return Admit::Tampered;
    }
    return Admit::Allow;
}

std::optional<std::string> ProjectionRegistry::displayFor(ProjectionToken token) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const std::string* display = nullptr;
    if (findEntry(token.id, &display, nullptr) == nullptr) {
        return std::nullopt;
    }
    return *display;
}

ProjectionRegistry::Admit ProjectionRegistry::admitBound(ProjectionToken token,
                                                         std::string_view projection,
                                                         Binding current) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Partition* partition = nullptr;
    const Entry* entry = findEntry(token.id, nullptr, &partition);
    if (entry == nullptr) {
        return Admit::Unsigned;
    }
    if (token.tag != entry->tag || entry->tag != tagFor(token.id, projection)) {
        return Admit::Tampered;
    }
    if (!entry->binding || token.id < partition->maxIssuedId ||
        current.revision != entry->binding->revision ||
        current.timeNs < entry->binding->timeNs ||
        current.timeNs - entry->binding->timeNs >= kBoundTokenLifetimeNs) {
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
