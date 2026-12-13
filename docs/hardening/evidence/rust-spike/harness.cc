// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "a2ui_rust_spike.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

#ifdef A2UI_SPIKE_CPP_BASELINE
#include "bounded_json.h"
#include "restriction_policy.h"
#endif

namespace {

const std::string payload = R"({"components":[{"type":"Text","value":"Ready"}],"active":true})";

int32_t validate(std::string_view json) {
    return a2ui_spike_validate_json(reinterpret_cast<const uint8_t*>(json.data()), json.size());
}

void require(bool condition, const char* label) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        std::exit(1);
    }
}

#ifdef A2UI_SPIKE_CPP_BASELINE
uint32_t cppPolicy(uint32_t mask, bool trustworthy) {
    const auto restrictions = static_cast<int>(mask);
    const auto allowed = trustworthy ? a2ui::allowedComponents(restrictions)
                                     : a2ui::failClosedComponents();
    const auto video = allowed.test(a2ui::indexOf(a2ui::ComponentType::Video));
    const auto listening = a2ui::allowsListening(restrictions, trustworthy);
    return (static_cast<uint32_t>(A2UI_SPIKE_VIDEO) * video)
           | (static_cast<uint32_t>(A2UI_SPIKE_LISTEN) * listening);
}
#endif

void correctness() {
    require(validate(payload) == A2UI_SPIKE_VALID, "valid JSON");
    require(validate(R"({"x":[1,]})") == A2UI_SPIKE_MALFORMED, "malformed JSON");
    require(validate(std::string_view("[]\0", 3)) == A2UI_SPIKE_MALFORMED, "raw NUL");
    require(validate("") == A2UI_SPIKE_MALFORMED, "empty input");
    require(validate(std::string(32, '[') + std::string(32, ']')) == A2UI_SPIKE_VALID, "at depth cap");
    require(validate(std::string(33, '[') + std::string(33, ']')) == A2UI_SPIKE_LIMIT, "over depth");
    require(validate(std::string(65537, ' ')) == A2UI_SPIKE_LIMIT, "over byte cap");
    require(a2ui_spike_validate_json(nullptr, 3) == A2UI_SPIKE_BAD_POINTER, "null pointer");
    require(a2ui_spike_policy(0, 1) == (A2UI_SPIKE_VIDEO | A2UI_SPIKE_LISTEN), "parked");
    require(a2ui_spike_policy(0x1ff, 1) == 0, "fully restricted driving");
    require(a2ui_spike_policy(0, 0) == 0 && a2ui_spike_policy(0, 2) == 0, "untrusted");
    require(a2ui_spike_policy(0x20, 1) == A2UI_SPIKE_LISTEN, "limit content");
#ifdef A2UI_SPIKE_CPP_BASELINE
    for (uint32_t mask = 0; mask <= 0x1ff; ++mask) {
        for (uint8_t trustworthy : {0, 1}) {
            require(a2ui_spike_policy(mask, trustworthy) == cppPolicy(mask, trustworthy),
                    "C++ policy parity");
        }
    }
    std::puts("C++ policy parity: 1024 mask/trust combinations");
#endif
    std::puts("Rust spike correctness checks passed");
}

template <typename Run>
void measure(const char* label, int count, Run run) {
    using Clock = std::chrono::steady_clock;
    std::array<double, 7> samples{};
    volatile uint32_t sink = 0;
    for (int i = 0; i < 1000; ++i) {
        sink = run(i);
    }
    for (double& sample : samples) {
        const auto start = Clock::now();
        for (int i = 0; i < count; ++i) {
            sink = run(i);
        }
        sample = std::chrono::duration<double, std::nano>(Clock::now() - start).count() / count;
    }
    std::sort(samples.begin(), samples.end());
    std::printf("%s: %.2f ns/call (median of 7 x %d; sink=%u)\n",
                label, samples[3], count, static_cast<unsigned>(sink));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--probe") == 0) {
        return validate(payload) == A2UI_SPIKE_VALID && a2ui_spike_policy(0, 1) == 3 ? 0 : 1;
    }
    if (argc == 2 && std::strcmp(argv[1], "--smoke") == 0) {
        correctness();
        return 0;
    }
    if (argc != 1) {
        std::fprintf(stderr, "usage: %s [--smoke|--probe]\n", argv[0]);
        return 2;
    }
    correctness();
#ifdef __linux__
    std::printf("Linux host measurement (%zu-byte valid JSON; not QNX target)\n", payload.size());
    measure("Rust FFI policy", 1000000, [](int i) { return a2ui_spike_policy(i & 0x1ff, 1); });
    measure("Rust FFI JSON validation", 100000, [](int) { return validate(payload); });
#ifdef A2UI_SPIKE_CPP_BASELINE
    measure("C++ policy", 1000000, [](int i) { return cppPolicy(i & 0x1ff, true); });
    measure("C++ bounded JSON + DOM", 100000, [](int) {
        return static_cast<uint32_t>(a2ui::BoundedJsonParser::parse(payload).size());
    });
#endif
#endif
}
