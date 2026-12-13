// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
mod core;

/// # Safety
/// A non-null pointer with a nonzero in-range size must point to that many
/// readable, unmodified bytes in one allocation for the duration of the call.
#[no_mangle]
pub unsafe extern "C" fn a2ui_spike_validate_json(bytes: *const u8, size: usize) -> i32 {
    if size > core::MAX_BYTES {
        return core::LIMIT;
    }
    if bytes.is_null() {
        return 3;
    }
    if size == 0 {
        return core::MALFORMED;
    }
    // SAFETY: the ABI requires a readable, unmodified span for this call.
    core::validate(unsafe { std::slice::from_raw_parts(bytes, size) })
}

#[no_mangle]
pub extern "C" fn a2ui_spike_policy(restrictions: u32, trustworthy: u8) -> u32 {
    core::policy(restrictions, trustworthy == 1)
}
