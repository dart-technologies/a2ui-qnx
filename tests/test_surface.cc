// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Port of A2uiSurfaceTest: data-model pointers, merge, projection, guards.
#include "a2ui_test.h"
#include "protocol_exception.h"
#include "protocol_versions.h"
#include "surface.h"
#include "test_helpers.h"

using namespace a2ui;

namespace {

Json propsWith(std::initializer_list<std::pair<const char*, Json>> entries) {
    Json props = Json::object();
    for (const auto& [key, value] : entries) {
        props[key] = value;
    }
    return props;
}

}  // namespace

TEST(writeAndReadNestedPaths) {
    Surface surface("s", "automotive");
    surface.writeDataModel("/user/name", Json("Ada"));
    CHECK_EQ(surface.readDataModel("/user/name").get<std::string>(), "Ada");
    CHECK(surface.readDataModel("/nothing/here").is_null());
}

TEST(pointerThroughNonObjectIsMalformed) {
    Surface surface("s", "automotive");
    surface.writeDataModel("/track", Json("Kind of Blue"));
    CHECK_THROWS_CATEGORY(surface.writeDataModel("/track/title", Json("x")), ProtocolException,
                          ProtocolCategory::Malformed);
    CHECK_THROWS_CATEGORY(surface.readDataModel("/track/title"), ProtocolException,
                          ProtocolCategory::Malformed);
}

TEST(badPointerEscapesAreMalformed) {
    Surface surface("s", "automotive");
    CHECK_THROWS_CATEGORY(surface.writeDataModel("not-a-pointer", Json(1)), ProtocolException,
                          ProtocolCategory::Malformed);
    CHECK_THROWS_CATEGORY(surface.writeDataModel("/bad~escape", Json(1)), ProtocolException,
                          ProtocolCategory::Malformed);
    CHECK_THROWS_CATEGORY(surface.writeDataModel("/trailing~", Json(1)), ProtocolException,
                          ProtocolCategory::Malformed);
    surface.writeDataModel("/a~0b~1c", Json(1));
    CHECK_EQ(surface.readDataModel("/a~0b~1c").get<int>(), 1);
}

TEST(nullDeletesOnV1ButStoresPre10) {
    Surface v1("s", std::string(kProtocolV1), std::nullopt, Json::object(), false);
    v1.writeDataModel("/k", Json("v"));
    v1.writeDataModel("/k", Json(nullptr));
    CHECK(v1.readDataModel("/k").is_null());

    Surface v09("s", std::string(kProtocolV09), std::optional<std::string>("automotive"),
                Json::object(), false);
    v09.writeDataModel("/k", Json("v"));
    v09.writeDataModel("/k", Json(nullptr));
    Json stored = v09.dataModel();
    CHECK(stored.contains("k"));
    CHECK(stored["k"].is_null());
}

TEST(rootMustRemainAnObject) {
    Surface surface("s", "automotive");
    CHECK_THROWS_CATEGORY(surface.writeDataModel("", Json("nope")), ProtocolException,
                          ProtocolCategory::Malformed);
}

TEST(putComponentMergesInPlace) {
    Surface surface("s", "automotive");
    surface.putComponent("t", propsWith({{"id", "t"}, {"component", "Text"}}));
    surface.putComponent("t", propsWith({{"title", "late"}}));
    Component projected = surface.project("t");
    CHECK_EQ(projected.title().value_or(""), "late");
}

TEST(boundTitleTracksTheModel) {
    Surface surface("s", "automotive");
    surface.writeDataModel("/track", Json("Kind of Blue"));
    surface.putComponent("t", propsWith({{"id", "t"},
                                         {"component", "Text"},
                                         {"title", propsWith({{"path", "/track"}})}}));
    CHECK_EQ(surface.project("t").title().value_or(""), "Kind of Blue");
    surface.writeDataModel("/track", Json("Blue Train"));
    CHECK_EQ(surface.project("t").title().value_or(""), "Blue Train");
}

TEST(absentBindingResolvesToNull_notTheLiteralPointer) {
    Surface surface("s", "automotive");
    surface.putComponent("t", propsWith({{"id", "t"},
                                         {"component", "Text"},
                                         {"title", propsWith({{"path", "/nothing/here"}})}}));
    CHECK(!surface.project("t").title().has_value());
}

TEST(nonStringBindingIsStringified) {
    Surface surface("s", "automotive");
    surface.writeDataModel("/count", Json(42));
    surface.putComponent("t", propsWith({{"id", "t"},
                                         {"component", "Text"},
                                         {"title", propsWith({{"path", "/count"}})}}));
    CHECK_EQ(surface.project("t").title().value_or(""), "42");
}

TEST(unknownChildUnknownRootAndCyclesAreIntegrityErrors) {
    Surface surface("s", "automotive");
    surface.putComponent("a", propsWith({{"id", "a"},
                                         {"component", "Column"},
                                         {"children", Json::array({"ghost"})}}));
    CHECK_THROWS_CATEGORY(surface.project("a"), ProtocolException, ProtocolCategory::Integrity);
    CHECK_THROWS_CATEGORY(surface.project("missing"), ProtocolException,
                          ProtocolCategory::Integrity);

    Surface loop("s", "automotive");
    loop.putComponent("x", propsWith({{"id", "x"},
                                      {"component", "Column"},
                                      {"children", Json::array({"y"})}}));
    loop.putComponent("y", propsWith({{"id", "y"},
                                      {"component", "Column"},
                                      {"children", Json::array({"x"})}}));
    CHECK_THROWS_CATEGORY(loop.project("x"), ProtocolException, ProtocolCategory::Integrity);
}

TEST(misshapenChildrenAreMalformed) {
    // Present-but-misshapen children reject: silently dropping a non-array
    // would render a subtree the agent believes exists. (Missing children
    // stays a leaf: see diamondRepeatRejectsWithoutCycling's "a".)
    Surface nonArray("s", "automotive");
    nonArray.putComponent("root", propsWith({{"id", "root"},
                                             {"component", "Column"},
                                             {"children", Json("store")}}));
    nonArray.putComponent("store", propsWith({{"id", "store"}, {"component", "Text"}}));
    CHECK_THROWS_CATEGORY(nonArray.project("root"), ProtocolException,
                          ProtocolCategory::Malformed);

    Surface nonString("s", "automotive");
    nonString.putComponent("root", propsWith({{"id", "root"},
                                              {"component", "Column"},
                                              {"children", Json::array({7})}}));
    nonString.putComponent("store", propsWith({{"id", "store"}, {"component", "Text"}}));
    CHECK_THROWS_CATEGORY(nonString.project("root"), ProtocolException,
                          ProtocolCategory::Malformed);
}

TEST(nonStringComponentIsMalformed) {
    // A present-but-non-string "component" rejects as Malformed (wire
    // shape), not a bare type_error the seam would call integrity.
    Surface surface("s", "automotive");
    surface.putComponent("root", propsWith({{"id", "root"}, {"component", Json(7)}}));
    CHECK_THROWS_CATEGORY(surface.project("root"), ProtocolException,
                          ProtocolCategory::Malformed);
}

TEST(nullIntermediateReadsNull) {
    // A null intermediate holds no values below it: same answer as a
    // missing key (writeDataModel replaces nulls with objects, so read
    // must not throw where write proceeds).
    Surface v09("s", std::string(kProtocolV09), std::optional<std::string>("automotive"),
                Json::object(), false);
    v09.writeDataModel("/a", Json(nullptr));
    CHECK(v09.readDataModel("/a/b").is_null());
}

TEST(diamondRepeatRejectsWithoutCycling) {
    // Same child twice, no cycle, depth 2: only the repeat check fires (the
    // depth cap would never trip here), so this pins repeat rejection itself.
    Surface surface("s", "automotive");
    surface.putComponent("root", propsWith({{"id", "root"},
                                            {"component", "Column"},
                                            {"children", Json::array({"a", "a"})}}));
    surface.putComponent("a", propsWith({{"id", "a"}, {"component", "Text"}}));
    CHECK_THROWS_CATEGORY(surface.project("root"), ProtocolException,
                          ProtocolCategory::Integrity);
}

TEST(deepChainTripsTheDepthCap) {
    Surface surface("s", "automotive");
    constexpr int kChain = 70;  // over kMaxProjectionDepth (64)
    for (int i = 0; i < kChain; ++i) {
        std::string id = "n" + std::to_string(i);
        std::string next = "n" + std::to_string(i + 1);
        surface.putComponent(id, propsWith({{"id", id.c_str()},
                                            {"component", "Column"},
                                            {"children", Json::array({next})}}));
    }
    surface.putComponent("n" + std::to_string(kChain),
                         propsWith({{"id", "leaf"}, {"component", "Text"}}));
    CHECK_THROWS_CATEGORY(surface.project("n0"), ProtocolException,
                          ProtocolCategory::Integrity);
}

TEST(outOfCatalogTypeIsCatalogError) {
    Surface surface("s", "automotive");
    surface.putComponent("t", propsWith({{"id", "t"}, {"component", "Frobnicate"}}));
    CHECK_THROWS_CATEGORY(surface.project("t"), ProtocolException, ProtocolCategory::Catalog);
}

TEST(typoedActionClassIsRefused_notReadAsAbsent) {
    Surface surface("s", "automotive");
    surface.putComponent("b", propsWith({{"id", "b"},
                                         {"component", "Button"},
                                         {"action", "purchase"},
                                         {"actionClass", "CONSEQUENTAIL"}}));
    CHECK_THROWS_CATEGORY(surface.project("b"), ProtocolException, ProtocolCategory::Malformed);
}

TEST(requireDeclaredActionValidatesOwnership) {
    Surface surface("s", "automotive");
    surface.putComponent("b", propsWith({{"id", "b"},
                                         {"component", "Button"},
                                         {"action", "purchase"}}));
    CHECK_EQ(surface.requireDeclaredAction("b"), "purchase");
    CHECK_THROWS_CATEGORY(surface.requireDeclaredAction("ghost"), ProtocolException,
                          ProtocolCategory::Integrity);
    surface.putComponent("t", propsWith({{"id", "t"}, {"component", "Text"}}));
    CHECK_THROWS_CATEGORY(surface.requireDeclaredAction("t"), ProtocolException,
                          ProtocolCategory::Integrity);
}

A2UI_TEST_MAIN()
