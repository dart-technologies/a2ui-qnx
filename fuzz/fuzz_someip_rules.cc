// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// libFuzzer harness: the SOME/IP rule loader returns false on hostile
// input (a throw past its catch-all is a finding, so nothing is caught).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "someip_map.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string input(reinterpret_cast<const char*>(data), size);
    std::vector<a2ui::ports::SomeipRule> rules;
    (void)a2ui::ports::parseSomeipRules(input, rules);
    return 0;
}
