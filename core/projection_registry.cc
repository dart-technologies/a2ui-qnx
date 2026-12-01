// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "projection_registry.h"

namespace a2ui {

ProjectionRegistry::ProjectionRegistry(uint64_t salt, size_t capacity)
    : salt_(salt), capacity_(capacity == 0 ? 1 : capacity) {}

uint64_t ProjectionRegistry::tagFor(uint64_t salt, uint64_t id, std::string_view projection) {
    // FNV-1a 64 over little-endian salt, little-endian id, then raw bytes.
    uint64_t hash = 0xcbf29ce484222325ULL;
    auto mix = [&hash](uint64_t word) {
        for (int i = 0; i < 8; ++i) {
            hash ^= static_cast<uint8_t>((word >> (i * 8)) & 0xff);
            hash *= 0x100000001b3ULL;
        }
    };
    mix(salt);
    mix(id);
    for (char c : projection) {
        hash ^= static_cast<uint8_t>(c);
        hash *= 0x100000001b3ULL;
    }
    return hash;
}

ProjectionToken ProjectionRegistry::issue(const std::string& display,
                                                    std::string_view projection, int mask,
                                                    bool trustworthy) {
    std::lock_guard<std::mutex> lock(mutex_);
    ProjectionToken token;
    token.id = ++nextId_;  // 0 stays reserved: default tokens never admit.
    token.tag = tagFor(salt_, token.id, projection);
    Partition& partition = partitions_[display];
    partition.entries.push_back(Entry{token.id, token.tag, mask, trustworthy});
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
    return entry->tag == tagFor(salt_, token.id, projection) ? Admit::Allow : Admit::Tampered;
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
                                                         std::string_view projection, int curMask,
                                                         bool curTrustworthy) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const Partition* partition = nullptr;
    const Entry* entry = findEntry(token.id, nullptr, &partition);
    if (entry == nullptr) {
        return Admit::Unsigned;
    }
    if (entry->tag != tagFor(salt_, token.id, projection)) {
        return Admit::Tampered;
    }
    if (token.id < partition->maxIssuedId) {
        return Admit::Superseded;  // a newer projection exists for this display
    }
    // Effective masks: untrusted decides as fully restricted on both sides.
    int issued = entry->trustworthy ? entry->mask : 0x1ff;
    int current = curTrustworthy ? curMask : 0x1ff;
    if ((current & issued) != current) {
        return Admit::Superseded;  // current state escapes the issuance state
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
