// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#ifndef A2UI_RUNTIME_KEY_H_
#define A2UI_RUNTIME_KEY_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace a2ui {

class RuntimeKey final {
  public:
    static constexpr std::size_t kSize = 32;
    using Bytes = std::array<uint8_t, kSize>;

    // Implemented by the platform port; null means no trustworthy key.
    static std::unique_ptr<const RuntimeKey> generate();
    ~RuntimeKey() { erase(bytes_.data(), bytes_.size()); }

    RuntimeKey(const RuntimeKey&) = delete;
    RuntimeKey& operator=(const RuntimeKey&) = delete;

    const Bytes& bytes() const noexcept { return bytes_; }

    // Volatile writes must survive optimization, including dead-store removal.
    static void erase(void* data, std::size_t size) noexcept {
        auto* bytes = static_cast<volatile unsigned char*>(data);
        while (size != 0) {
            *bytes++ = 0;
            --size;
        }
    }

  private:
    RuntimeKey() = default;
    Bytes bytes_{};
};

}  // namespace a2ui

#endif
