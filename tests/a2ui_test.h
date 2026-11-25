// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// Minimal test framework (~90 lines, zero dependencies): the same test files
// build on the Linux host AND on QNX, which is the whole point of core/.
// Usage: TEST(name) { CHECK(a == b); } — one main() per binary via
// A2UI_TEST_MAIN.
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace a2ui_test {

struct Case {
    std::string name;
    std::function<void()> body;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& failures() {
    static int count = 0;
    return count;
}

inline std::string& currentTest() {
    static std::string name;
    return name;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> body) {
        registry().push_back({name, std::move(body)});
    }
};

inline void fail(const char* file, int line, const std::string& what) {
    ++failures();
    std::cout << "FAIL " << currentTest() << " (" << file << ":" << line << "): " << what << "\n";
}

inline int runAll() {
    int ran = 0;
    for (const Case& test : registry()) {
        currentTest() = test.name;
        try {
            test.body();
        } catch (const std::exception& e) {
            fail("?", 0, std::string("unexpected throw: ") + e.what());
        } catch (...) {
            fail("?", 0, "unexpected unknown throw");
        }
        ++ran;
    }
    std::cout << (failures() == 0 ? "PASS" : "FAIL") << ": " << ran << " tests, " << failures()
              << " failures\n";
    return failures() == 0 ? 0 : 1;
}

}  // namespace a2ui_test

#define TEST(name)                                                                    \
    static void a2ui_test_body_##name();                                              \
    static ::a2ui_test::Registrar a2ui_test_reg_##name(#name, &a2ui_test_body_##name); \
    static void a2ui_test_body_##name()

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            ::a2ui_test::fail(__FILE__, __LINE__, "CHECK failed: " #cond);                \
        }                                                                                \
    } while (0)

#define CHECK_EQ(a, b)                                                              \
    do {                                                                            \
        auto&& a2ui_lhs = (a);                                                      \
        auto&& a2ui_rhs = (b);                                                      \
        if (!(a2ui_lhs == a2ui_rhs)) {                                              \
            std::ostringstream a2ui_msg;                                            \
            a2ui_msg << "CHECK_EQ failed: " #a " != " #b;                            \
            ::a2ui_test::fail(__FILE__, __LINE__, a2ui_msg.str());                   \
        }                                                                           \
    } while (0)

#define CHECK_THROWS_AS(stmt, exc)                                                  \
    do {                                                                            \
        bool a2ui_threw = false;                                                    \
        try {                                                                       \
            stmt;                                                                   \
        } catch (const exc&) {                                                      \
            a2ui_threw = true;                                                      \
        }                                                                           \
        if (!a2ui_threw) {                                                          \
            ::a2ui_test::fail(__FILE__, __LINE__, "CHECK_THROWS_AS failed: " #stmt); \
        }                                                                           \
    } while (0)

#define CHECK_THROWS_CATEGORY(stmt, exc, cat)                                        \
    do {                                                                            \
        bool a2ui_threw = false;                                                    \
        try {                                                                       \
            stmt;                                                                   \
        } catch (const exc& e) {                                                    \
            a2ui_threw = true;                                                      \
            if (e.category() != (cat)) {                                            \
                ::a2ui_test::fail(__FILE__, __LINE__,                               \
                                  "wrong category for: " #stmt);                    \
            }                                                                       \
        }                                                                           \
        if (!a2ui_threw) {                                                          \
            ::a2ui_test::fail(__FILE__, __LINE__, "expected throw: " #stmt);         \
        }                                                                           \
    } while (0)

#define A2UI_TEST_MAIN() \
    int main() {         \
        return ::a2ui_test::runAll(); \
    }
