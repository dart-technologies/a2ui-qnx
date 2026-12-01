// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// libFuzzer harness: the CAN rule loader returns false on hostile input
// (a throw past its catch-all is a finding, so nothing is caught here).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "can_map.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string input(reinterpret_cast<const char*>(data), size);
    std::vector<a2ui::ports::CanRule> rules;
    (void)a2ui::ports::parseCanRules(input, rules);
    return 0;
}
