// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#include "random_salt.h"

#include <string>

namespace a2ui {
namespace ports {

bool parseSaltHex(const char* text, uint64_t& out) {
    if (text == nullptr) {
        return false;
    }
    std::string digits(text);
    if (digits.size() != 16) {
        return false;
    }
    for (char c : digits) {
        bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                   (c >= 'A' && c <= 'F');
        if (!hex) {
            return false;
        }
    }
    uint64_t value = 0;
    for (char c : digits) {
        value <<= 4;
        if (c >= '0' && c <= '9') {
            value |= static_cast<uint64_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            value |= static_cast<uint64_t>(c - 'a' + 10);
        } else {
            value |= static_cast<uint64_t>(c - 'A' + 10);
        }
    }
    out = value;
    return true;
}

}  // namespace ports
}  // namespace a2ui
