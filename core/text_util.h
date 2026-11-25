// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

#include <string>
#include <string_view>

namespace a2ui {

// Trims ASCII whitespace (Java String.trim removes <= U+0020) from both ends.
std::string trimAscii(std::string_view text);

// Lowercases ASCII A-Z. Java uses Locale.ROOT (Unicode-aware); every upstream
// assertion is ASCII-only, so this is observably identical on the suite.
std::string lowerAscii(std::string_view text);

// Truncates to max Unicode scalar values including the ellipsis, mirroring
// A2uiPruner.truncate: null/empty handling is the caller's (std::optional);
// max <= 0 yields "", max == 1 yields "…" (U+2026, one scalar). Never splits
// a multi-byte sequence (the UTF-8 analogue of the surrogate-pair rule).
// Invalid bytes are passed through one unit each rather than crashing.
std::string truncateUtf8(std::string_view text, int max);

}  // namespace a2ui
