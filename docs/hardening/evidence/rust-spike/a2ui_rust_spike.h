// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#ifndef A2UI_RUST_SPIKE_H
#define A2UI_RUST_SPIKE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    A2UI_SPIKE_VALID = 0,
    A2UI_SPIKE_MALFORMED = 1,
    A2UI_SPIKE_LIMIT = 2,
    A2UI_SPIKE_BAD_POINTER = 3,
    A2UI_SPIKE_VIDEO = 1,
    A2UI_SPIKE_LISTEN = 2,
};

// For a non-null pointer and 0 < size <= 65536, bytes must span one allocation
// and be readable and unmodified for the call. The library never retains bytes.
int32_t a2ui_spike_validate_json(const uint8_t* bytes, size_t size);

// Returns video/listening flags; any trust value other than 1 is untrusted.
uint32_t a2ui_spike_policy(uint32_t restrictions, uint8_t trustworthy);

#ifdef __cplusplus
}
#endif

#endif
