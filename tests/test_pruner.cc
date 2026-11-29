// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiPrunerTest (structure, clamping, and the UTF-8 truncation rule).
#include <string>

#include "a2ui_test.h"
#include "component_type.h"
#include "pruner.h"
#include "restriction_policy.h"
#include "text_util.h"
#include "test_helpers.h"
#include "value_limits.h"
#include "visible_tree.h"

using namespace a2ui;

TEST(allowedLeafSurvives) {
    auto pruned = pruneTree(leaf(ComponentType::Button, "ok"), allowedComponents(kBaseline));
    CHECK(pruned.has_value());
    CHECK_EQ(pruned->type(), ComponentType::Button);
}

TEST(disallowedLeafIsRemoved) {
    auto pruned =
        pruneTree(leaf(ComponentType::Video, "clip"), allowedComponents(kFullyRestricted));
    CHECK(!pruned.has_value());
}

TEST(pruningRemovesAtEveryDepth) {
    Component::Builder root(ComponentType::Column);
    root.addChild(leaf(ComponentType::Text, "a"));
    Component::Builder row(ComponentType::Row);
    row.addChild(leaf(ComponentType::Video, "deep"));
    root.addChild(std::move(row).build());
    Component tree = std::move(root).build();
    auto pruned = pruneTree(tree, allowedComponents(kFullyRestricted));
    CHECK(pruned.has_value());
    CHECK_EQ(countOfType(&*pruned, ComponentType::Video), 0);
    CHECK_EQ(countOfType(&*pruned, ComponentType::Text), 1);
}

TEST(disallowedContainerTakesItsLegalChildrenWithIt) {
    Component::Builder modal(ComponentType::Modal);
    modal.addChild(leaf(ComponentType::Text, "behind glass"));
    auto pruned = pruneTree(std::move(modal).build(), allowedComponents(kLimitContent));
    CHECK(!pruned.has_value());
}

TEST(pruningIsNonDestructive) {
    Component tree = leaf(ComponentType::Video, "clip");
    auto pruned = pruneTree(tree, allowedComponents(kFullyRestricted));
    CHECK(!pruned.has_value());
    CHECK_EQ(tree.type(), ComponentType::Video);
    CHECK_EQ(tree.title().value_or(""), "clip");
}

TEST(emptyAllowedSetRemovesEverything) {
    auto pruned = pruneTree(leaf(ComponentType::Text, "x"), ComponentSet());
    CHECK(!pruned.has_value());
}

TEST(countOfTypeOnAbsentTreeIsZero) {
    CHECK_EQ(countOfType(nullptr, ComponentType::Text), 0);
}

TEST(truncateKeepsEmojiWhole) {
    // U+1F600 is one scalar value in four UTF-8 bytes: max=2 keeps it + "…".
    std::string emojiTitle = std::string("A\xF0\x9F\x98\x80" "B-long-title");
    CHECK_EQ(truncateUtf8(emojiTitle, 2), std::string("A\xE2\x80\xA6"));
    CHECK_EQ(truncateUtf8("abcdef", 4), "abc\xE2\x80\xA6");
    CHECK_EQ(truncateUtf8("abc", 3), "abc");
    CHECK_EQ(truncateUtf8("abc", 1), "\xE2\x80\xA6");
    CHECK_EQ(truncateUtf8("abc", 0), "");
}

TEST(trimAsciiStripsAllControlBytes) {
    CHECK_EQ(trimAscii("  padded\t"), "padded");
    CHECK_EQ(trimAscii("\x01\x02mid\x03\x04"), "mid");
    CHECK_EQ(trimAscii("clean"), "clean");
}

TEST(agentVoicePhraseIsClampedToTheVehicleBudget) {
    Component::Builder button(ComponentType::Button);
    button.setId("b")
        .setTitle("Play")
        .setAction("play")
        .setVoicePhrase("play the entire album start to finish");
    auto limited = applyLimits(std::move(button).build(),
                               ValueLimits::degenerateForTesting(12, 100, 10));
    CHECK(limited.has_value());
    // 12 - 6 (say-hint overhead) = 6 scalars: 5 kept + ellipsis.
    CHECK_EQ(limited->voicePhrase().value_or(""), "play \xE2\x80\xA6");
}

TEST(titleFallbackIsNotTurnedIntoADeclaredPhrase) {
    // Clamp the declared phrase, not the effective one, or the title becomes
    // a declaration.
    Component::Builder button(ComponentType::Button);
    button.setId("play").setTitle("Play").setAction("play");
    auto limited = applyLimits(std::move(button).build(), ValueLimits::unrestricted());
    CHECK(limited.has_value());
    CHECK(!limited->declaredVoicePhrase().has_value());
    CHECK_EQ(limited->voicePhrase().value_or(""), "Play");
}

TEST(contentBudgetIsSpentPreOrder) {
    Component::Builder list(ComponentType::List);
    for (const char* title : {"one", "two", "three"}) {
        Component::Builder row(ComponentType::Row);
        row.addChild(leaf(ComponentType::Text, title));
        list.addChild(std::move(row).build());
    }
    // Rows are layout-only, so items = root + 3 texts = 4 against a budget
    // of 2: the root and the first text survive. Empty rows survive too (the
    // budget counts content, and layout nodes are free), so all three rows are
    // present but only the first still has its text.
    auto limited =
        applyLimits(std::move(list).build(), ValueLimits::degenerateForTesting(100, 2, 10));
    CHECK(limited.has_value());
    CHECK_EQ(limited->children().size(), 3u);
    CHECK_EQ(limited->children()[0].children().size(), 1u);
    CHECK_EQ(limited->children()[0].children()[0].title().value_or(""), "one");
    CHECK_EQ(limited->children()[1].children().size(), 0u);
    CHECK_EQ(limited->children()[2].children().size(), 0u);
}

TEST(depthLimitCutsSubtrees_neverFlattens) {
    Component::Builder column(ComponentType::Column);
    Component::Builder row(ComponentType::Row);
    row.addChild(leaf(ComponentType::Text, "deep"));
    column.addChild(std::move(row).build());
    auto limited =
        applyLimits(std::move(column).build(), ValueLimits::degenerateForTesting(100, 100, 2));
    CHECK(limited.has_value());
    CHECK_EQ(limited->children().size(), 1u);
    CHECK_EQ(limited->children()[0].children().size(), 0u);
}

A2UI_TEST_MAIN()
