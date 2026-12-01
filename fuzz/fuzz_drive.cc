// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// libFuzzer harness: the full drive transaction renders a response or an
// error shape for hostile input. driveTransaction never throws by
// contract, so nothing is caught here: any escape is a finding.
#include <cstddef>
#include <cstdint>
#include <string>

#include "endpoint.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string input(reinterpret_cast<const char*>(data), size);
    (void)a2ui::driveTransaction(input);
    return 0;
}
