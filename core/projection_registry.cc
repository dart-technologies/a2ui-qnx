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

ProjectionToken ProjectionRegistry::issue(std::string_view projection) {
    std::lock_guard<std::mutex> lock(mutex_);
    ProjectionToken token;
    token.id = ++nextId_;  // 0 stays reserved: default tokens never admit.
    token.tag = tagFor(salt_, token.id, projection);
    entries_.emplace_back(token.id, token.tag);
    while (entries_.size() > capacity_) {
        entries_.pop_front();
    }
    return token;
}

ProjectionRegistry::Admit ProjectionRegistry::admit(ProjectionToken token,
                                                    std::string_view projection) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [id, tag] : entries_) {
        if (id != token.id) {
            continue;
        }
        return tag == tagFor(salt_, token.id, projection) ? Admit::Allow : Admit::Tampered;
    }
    return Admit::Unsigned;
}

const char* ProjectionRegistry::reason(Admit admit) {
    switch (admit) {
        case Admit::Allow:
            return "allow";
        case Admit::Tampered:
            return "projection-tampered";
        case Admit::Unsigned:
            return "unsigned-projection";
    }
    return "unsigned-projection";
}

}  // namespace a2ui
