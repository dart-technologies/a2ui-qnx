// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiVisibleTreeTest + the A2uiActionBinder notes/hint contract.
#include "a2ui_test.h"
#include "action_binder.h"
#include "test_helpers.h"
#include "visible_tree.h"

using namespace a2ui;

TEST(nullRootAndZeroLimitFailClosed) {
    CHECK(!visibleRoot(nullptr, 10).has_value());
    Component tree = leaf(ComponentType::Text, "x");
    CHECK(!visibleRoot(&tree, 0).has_value());
}

TEST(nonContainerRootKeepsEverything) {
    Component::Builder button(ComponentType::Button);
    button.setId("b").setTitle("Play").setAction("play").setVoicePhrase("play");
    Component tree = std::move(button).build();
    auto visible = visibleRoot(&tree, 10);
    CHECK(visible.has_value());
    CHECK_EQ(visible->action().value_or(""), "play");
    CHECK_EQ(visible->children().size(), 0u);
}

TEST(containerRootLosesInvokingFields) {
    Component::Builder column(ComponentType::Column);
    column.setId("c").setAction("open").setVoicePhrase("open");
    column.addChild(leaf(ComponentType::Text, "row one"));
    column.addChild(leaf(ComponentType::Text, "row two"));
    Component tree = std::move(column).build();
    auto visible = visibleRoot(&tree, 10);
    CHECK(visible.has_value());
    CHECK(!visible->action().has_value());
    CHECK(!visible->voicePhrase().has_value());
    CHECK(!visible->actionClass().has_value());
    CHECK_EQ(visible->children().size(), 2u);
}

TEST(contentLimitTruncatesRows) {
    Component::Builder list(ComponentType::List);
    list.addChild(leaf(ComponentType::Text, "one"));
    list.addChild(leaf(ComponentType::Text, "two"));
    Component tree = std::move(list).build();
    auto visible = visibleRoot(&tree, 1);
    CHECK(visible.has_value());
    CHECK_EQ(visible->children().size(), 1u);
    CHECK_EQ(visible->children()[0].title().value_or(""), "one");
}

TEST(rowDescendantsAreDropped) {
    Component::Builder column(ComponentType::Column);
    Component::Builder row(ComponentType::Row);
    row.addChild(leaf(ComponentType::Text, "nested"));
    column.addChild(std::move(row).build());
    Component tree = std::move(column).build();
    auto visible = visibleRoot(&tree, 10);
    CHECK(visible.has_value());
    CHECK_EQ(visible->children().size(), 1u);
    CHECK_EQ(visible->children()[0].children().size(), 0u);
}

TEST(containersAreListColumnCard) {
    CHECK(isContainer(ComponentType::List));
    CHECK(isContainer(ComponentType::Column));
    CHECK(isContainer(ComponentType::Card));
    CHECK(!isContainer(ComponentType::Row));
    CHECK(!isContainer(ComponentType::Button));
}

TEST(refusedAndEmptyNotesArePinned) {
    CHECK_EQ(kRefusedNote, "Unavailable while driving");
    CHECK_EQ(kEmptyWhileDrivingNote, "Nothing may be shown while driving");
}

TEST(voiceHintIsTheQuotedLowercasePhrase) {
    CHECK_EQ(voiceHint("Play"), "say \xE2\x80\x9Cplay\xE2\x80\x9D");
    CHECK_EQ(voiceHint("  PLAY the ALBUM  "), "say \xE2\x80\x9Cplay the album\xE2\x80\x9D");
}

A2UI_TEST_MAIN()
