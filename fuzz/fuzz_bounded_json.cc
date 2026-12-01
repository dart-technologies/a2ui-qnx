// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// libFuzzer harness: BoundedJsonParser must reject hostile input by
// throwing its documented exceptions, never crashing or hanging.
#include <cstddef>
#include <cstdint>
#include <string>

#include "bounded_json.h"
#include "protocol_exception.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    std::string input(reinterpret_cast<const char*>(data), size);
    try {
        (void)a2ui::BoundedJsonParser::parse(input);
    } catch (const a2ui::ProtocolException&) {
    } catch (const nlohmann::detail::exception&) {
    }
    return 0;
}
