// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Loader parity for the shipped rule-table examples: the files programs copy
// must parse in the loaders CI validates against the schemas. Takes the two
// example paths on argv (wired in tests/CMakeLists.txt, conformance style).
#include <cstdio>
#include <string>
#include <vector>

#include "a2ui_test.h"
#include "can_map.h"
#include "someip_map.h"

using namespace a2ui;

namespace {

std::string kCanPath;
std::string kSomeipPath;

std::string readFile(const std::string& path) {
    FILE* file = fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return {};
    }
    std::string text;
    char chunk[4096];
    size_t count = 0;
    while ((count = fread(chunk, 1, sizeof(chunk), file)) > 0) {
        text.append(chunk, count);
    }
    fclose(file);
    return text;
}

}  // namespace

TEST(canExampleParses) {
    CHECK(!kCanPath.empty());
    std::vector<ports::CanRule> rules;
    std::string text = readFile(kCanPath);
    CHECK(!text.empty());
    CHECK(parseCanRules(text, rules));
    CHECK_EQ(rules.size(), static_cast<std::size_t>(1));
    if (!rules.empty()) {
        CHECK_EQ(rules[0].display, "driver");
    }
}

TEST(someipExampleParses) {
    CHECK(!kSomeipPath.empty());
    std::vector<ports::SomeipRule> rules;
    std::string text = readFile(kSomeipPath);
    CHECK(!text.empty());
    CHECK(parseSomeipRules(text, rules));
    CHECK_EQ(rules.size(), static_cast<std::size_t>(1));
    if (!rules.empty()) {
        CHECK_EQ(rules[0].display, "driver");
    }
}

int main(int argc, char** argv) {
    if (argc > 2) {
        kCanPath = argv[1];
        kSomeipPath = argv[2];
    }
    return ::a2ui_test::runAll();
}
