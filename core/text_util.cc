// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "text_util.h"

namespace a2ui {
namespace {

bool isTrimmed(char c) {
    // Matches text_util.h: every byte at or below 0x20 trims, not just the
    // six C whitespace bytes (control bytes must not survive into layout).
    return static_cast<unsigned char>(c) <= 0x20;
}

// Length in bytes of the UTF-8 sequence starting at lead, or 1 for a lone
// continuation byte or invalid lead (defensive: never overruns, never loops).
size_t utf8SequenceLength(unsigned char lead, size_t remaining) {
    size_t want = 1;
    // ASCII and invalid leads both yield 1 by design (fast path +
    // defensive fallback, never merged).
    if ((lead & 0x80) == 0x00) {  // NOLINT: see above
        return 1;
    } else if ((lead & 0xE0) == 0xC0) {
        want = 2;
    } else if ((lead & 0xF0) == 0xE0) {
        want = 3;
    } else if ((lead & 0xF8) == 0xF0) {
        want = 4;
    } else {
        return 1;
    }
    return want <= remaining ? want : 1;
}

}  // namespace

std::string trimAscii(std::string_view text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && isTrimmed(text[begin])) {
        ++begin;
    }
    while (end > begin && isTrimmed(text[end - 1])) {
        --end;
    }
    return std::string(text.substr(begin, end - begin));
}

std::string lowerAscii(std::string_view text) {
    std::string out(text);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return out;
}

std::string truncateUtf8(std::string_view text, int max) {
    // Count scalar values first; short strings return untouched (as in Java,
    // where text.length() <= max returns the same string).
    size_t scalars = 0;
    for (size_t i = 0; i < text.size();) {
        i += utf8SequenceLength(static_cast<unsigned char>(text[i]), text.size() - i);
        ++scalars;
    }
    if (static_cast<long long>(scalars) <= max) {
        return std::string(text);
    }
    if (max <= 0) {
        return "";
    }
    static constexpr char kEllipsis[] = "\xE2\x80\xA6";  // U+2026
    if (max == 1) {
        return kEllipsis;
    }
    size_t keep = static_cast<size_t>(max - 1);
    size_t i = 0;
    for (size_t n = 0; n < keep && i < text.size(); ++n) {
        i += utf8SequenceLength(static_cast<unsigned char>(text[i]), text.size() - i);
    }
    return std::string(text.substr(0, i)) + kEllipsis;
}

}  // namespace a2ui
