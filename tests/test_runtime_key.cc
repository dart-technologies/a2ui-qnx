// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include <type_traits>

#include "a2ui_test.h"
#include "projection_registry.h"
#include "runtime_key.h"

using namespace a2ui;

static_assert(!std::is_default_constructible_v<RuntimeKey>);
static_assert(!std::is_copy_constructible_v<RuntimeKey>);
static_assert(!std::is_constructible_v<RuntimeKey, RuntimeKey::Bytes>);

TEST(freshKeysRejectPreviousInstanceToken) {
    const auto first = RuntimeKey::generate();
    const auto second = RuntimeKey::generate();
    CHECK(first && second);
    if (!first || !second) {
        return;
    }
    CHECK(first->bytes() != second->bytes());

    ProjectionRegistry a(*first);
    ProjectionRegistry b(*second);
    const auto old = a.issue("driver", "route card");
    CHECK(a.admit(old, "route card") == ProjectionRegistry::Admit::Allow);
    CHECK(b.admit(old, "route card") == ProjectionRegistry::Admit::Unsigned);
    const auto fresh = b.issue("driver", "route card");
    CHECK_EQ(old.id, fresh.id);
    CHECK(b.admit(old, "route card") == ProjectionRegistry::Admit::Tampered);
    CHECK(b.admit(fresh, "route card") == ProjectionRegistry::Admit::Allow);
}

TEST(eraseClearsEveryByteWithoutTouchingAdjacentBytes) {
    std::array<uint8_t, RuntimeKey::kSize + 2> buffer;
    buffer.fill(0xa5);
    RuntimeKey::erase(buffer.data() + 1, RuntimeKey::kSize);
    for (std::size_t i = 1; i + 1 < buffer.size(); ++i) {
        CHECK_EQ(buffer[i], 0);
    }
    CHECK_EQ(buffer.front(), 0xa5);
    CHECK_EQ(buffer.back(), 0xa5);
}

A2UI_TEST_MAIN()
