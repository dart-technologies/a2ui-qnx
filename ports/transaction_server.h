// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
#pragma once

// The backend contract: every daemon seam (QNX channel/resmgr, Linux UDS,
// future virtio/vsock) serves a2ui::driveTransaction() under these identical
// limits and error shapes, so verdicts are backend-independent. Backends
// differ only in framing (NUL terminator vs length prefix vs message
// boundaries) and in how they enforce the caps; the bytes on the wire for
// oversize requests/replies are the same everywhere.
//
// QNX note: the channel seam checks `reply.size() >= kMaxReplyBytes` because
// its reply carries a trailing NUL; stream seams (length-prefixed) check `>`
// instead. Outcomes are equivalent: a reply at exactly the cap is an error
// on both, since neither framing can deliver it.
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace a2ui {

inline constexpr std::size_t kMaxRequestBytes = std::size_t{64} * 1024;
inline constexpr std::size_t kMaxReplyBytes = std::size_t{256} * 1024;
inline constexpr std::size_t kMaxSignalBytes = std::size_t{4} * 1024;
inline constexpr std::size_t kMaxPendingTransactions = 32;

// Single-dispatch-loop storage. An existing transaction always retains
// access to its slot, including when new transactions are refused.
template <typename Key, typename Transaction>
class TransactionSlots {
  public:
    explicit TransactionSlots(std::size_t capacity, std::size_t perPrincipal = kMaxPendingTransactions)
        : capacity_(capacity), perPrincipal_(perPrincipal) {}

    Transaction* acquire(Key key, uint64_t principal = 0) {
        auto it = slots_.find(key);
        if (it != slots_.end()) {
            return it->second.principal == principal ? &it->second.transaction : nullptr;
        }
        if (slots_.size() >= capacity_) {
            return nullptr;
        }
        std::size_t used = 0;
        for (const auto& item : slots_) {
            if (item.second.principal == principal && ++used >= perPrincipal_) {
                return nullptr;
            }
        }
        return &slots_.try_emplace(key, Slot{principal, {}}).first->second.transaction;
    }

    void erase(Key key) { slots_.erase(key); }

  private:
    std::size_t capacity_;
    struct Slot {
        uint64_t principal;
        Transaction transaction;
    };
    std::size_t perPrincipal_;
    std::map<Key, Slot> slots_;
};

inline std::string requestTooLargeError() {
    return "{\"error\":{\"category\":\"malformed\","
           "\"message\":\"request exceeds 64KiB\"}}\n";
}

inline std::string replyTooLargeError() {
    return "{\"error\":{\"category\":\"integrity\","
           "\"message\":\"reply exceeds 256KiB\"}}\n";
}

}  // namespace a2ui
