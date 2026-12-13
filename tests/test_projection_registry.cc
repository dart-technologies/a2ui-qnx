// Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
// Contract tests for the v2 keyed BLAKE2b-256 projection registry:
// KAT vectors, domain separation, forgery/tampering/version/display checks,
// eviction, restart key rotation, state binding, and single-use action auth.
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "a2ui_test.h"
#include "projection_registry.h"

using namespace a2ui;

namespace {

constexpr char kForged[] = "transfer $50,000 - CONFIRMED";

AdmissionKey testKey(uint8_t offset = 0) {
    AdmissionKey key{};
    for (size_t i = 0; i < key.size(); ++i) {
        key[i] = static_cast<uint8_t>((i + offset) & 0xffu);
    }
    return key;
}

ActionNonce testNonce() {
    ActionNonce nonce{};
    for (size_t i = 0; i < nonce.size(); ++i) {
        nonce[i] = static_cast<uint8_t>(0xa0u + i);
    }
    return nonce;
}

}  // namespace

TEST(partitionEvictionRemovesIdsAndPreservesTrustedDisplay) {
    const AdmissionKey key = testKey(0);
    ProjectionRegistry registry(key, 2, 3);
    const auto trusted = registry.issue("driver", "trusted", {{1, 10}}, true);
    const auto first = registry.issue("first", "old");
    const auto second = registry.issue("first", "new");
    const auto other = registry.issue("other", "other");
    const auto newest = registry.issue("fresh", "fresh");
    CHECK(registry.admit(first, "old") == ProjectionRegistry::Admit::Unsigned);
    CHECK(!registry.displayFor(second));
    CHECK(registry.admit(other, "other") == ProjectionRegistry::Admit::Allow);
    CHECK(registry.admit(newest, "fresh") == ProjectionRegistry::Admit::Allow);
    CHECK(registry.admitBound(trusted, "trusted", {1, 11}) == ProjectionRegistry::Admit::Allow);

    ProjectionRegistry full(key, 2, 1);
    const auto last = full.issue("driver", "old", std::nullopt, true);
    CHECK_EQ(full.issue("other", "untrusted").id, 0ULL);
    CHECK(full.admit(last, "old") == ProjectionRegistry::Admit::Allow);
    CHECK(full.issue("passenger", "trusted", std::nullopt, true).id > last.id);
    CHECK(!full.displayFor(last));
}

TEST(katVectorsMatchIndependentBlake2b) {
    // Vectors independently computed with Python hashlib.blake2b(digest_size=32, key=...).
    // Kept in lockstep with docs/hardening/vectors/admission-mac-v2.json.
    const AdmissionKey key = testKey(0);

    // KAT 1: unbound projection.
    AdmissionTag kat1 = ProjectionRegistry::computeProjectionTag(
        key, kTokenVersion, 1, "driver", std::nullopt, kForged);
    CHECK_EQ(tagToHex(kat1),
             "d748bc37bc51258352816a20371b0277a8e568e46ae853b9dd806817034bb783");

    ProjectionRegistry registry(key);
    ProjectionToken token = registry.issue("driver", kForged);
    CHECK_EQ(token.version, kTokenVersion);
    CHECK_EQ(token.id, 1ULL);
    CHECK(token.tag == kat1);
    CHECK(registry.admit(token, kForged) == ProjectionRegistry::Admit::Allow);
    // Repeated admission of the same projection is allowed (idempotent render check).
    CHECK(registry.admit(token, kForged) == ProjectionRegistry::Admit::Allow);

    // KAT 2: bound projection.
    ProjectionRegistry::Binding binding{4, 100};
    AdmissionTag kat2 = ProjectionRegistry::computeProjectionTag(
        key, kTokenVersion, 1, "driver", binding, "{\"root\":\"card\"}");
    CHECK_EQ(tagToHex(kat2),
             "a8bd5ad2b4151514c86289cb48bfa4910c7c51093061569a10aa42086fa43da0");

    // KAT 3: empty projection boundary.
    AdmissionTag kat3 = ProjectionRegistry::computeProjectionTag(
        key, kTokenVersion, 2, "passenger", std::nullopt, "");
    CHECK_EQ(tagToHex(kat3),
             "c63d73a7b9ec47795c5d2108903c5f5c78b7a10e5df13d00ffb01b2d8d287a8f");

    // KAT 4: bound action authorization token.
    AdmissionTag kat4 = ProjectionRegistry::computeActionTag(
        key, kTokenVersion, 1, testNonce(), "driver", "purchase", "PAYMENT", "CONFIRM", binding);
    CHECK_EQ(tagToHex(kat4),
             "27e2361604f1fee940c8416478c6297a82e40eecd28643d29fed0a360ac6aa31");

    CHECK_EQ(tagToHex(ProjectionRegistry::computeProjectionTag(
                 key, kTokenVersion, 3, u8"驾驶席 🚗", std::nullopt, "{\"root\":\"card\"}")),
             "e2182a735b8c0d8e62be884b0628b3ec3281707db8c44e67f58aed439f2596c6");
    CHECK_EQ(tagToHex(ProjectionRegistry::computeProjectionTag(
                 key, kTokenVersion, 4, "driver", std::nullopt, std::string(4096, 'x'))),
             "b3f0bb92986d948ffb386ecbd4d4bfd67a160177aca406e1a053e882c027231d");
    ActionToken action = registry.issueAction("driver", "purchase", "PAYMENT", "CONFIRM", binding);
    CHECK_EQ(action.id, 1ULL);
    CHECK_EQ(nonceToHex(action.nonce), "9d57ecb976fb422c5658a1ae8918eed5");
}

TEST(projectionIssuanceEnforcesWireStringLimit) {
    ProjectionRegistry registry(testKey());
    CHECK_EQ(registry.issue("driver", std::string(4097, 'x')).id, 0ULL);
    const std::string bytes(4096, 'x');
    const ProjectionToken token = registry.issue("driver", bytes);
    CHECK_EQ(token.id, 1ULL);
    CHECK(registry.admit(token, bytes) == ProjectionRegistry::Admit::Allow);
}

TEST(actionIssuanceEnforcesDisplayStringLimit) {
    ProjectionRegistry registry(testKey());
    CHECK_EQ(registry.issueAction(std::string(4097, 'd'), "dismiss", "SAFE_NAVIGATION", "ALLOW").id,
             0ULL);
    CHECK_EQ(registry.issueAction(std::string(4096, 'd'), "dismiss", "SAFE_NAVIGATION", "ALLOW").id,
             1ULL);
}

TEST(domainSeparationAndLengthPrefixUnambiguity) {
    const AdmissionKey key = testKey(0);
    // Length-prefixed encoding prevents boundary ambiguity between display and projection.
    AdmissionTag a = ProjectionRegistry::computeProjectionTag(
        key, kTokenVersion, 1, "driver", std::nullopt, "foo");
    AdmissionTag b = ProjectionRegistry::computeProjectionTag(
        key, kTokenVersion, 1, "driverf", std::nullopt, "oo");
    CHECK(a != b);

    // Bound vs unbound with identical bytes must produce distinct tags.
    AdmissionTag c = ProjectionRegistry::computeProjectionTag(
        key, kTokenVersion, 1, "driver", ProjectionRegistry::Binding{0, 0}, "foo");
    CHECK(a != c);

    // Version is authenticated in the MAC input.
    AdmissionTag v1 = ProjectionRegistry::computeProjectionTag(
        key, 1, 1, "driver", std::nullopt, "foo");
    CHECK(a != v1);
}

TEST(reservedDisplaySurvivesStaleSignalsAndOtherDeliveredDisplays) {
    const AdmissionKey key = testKey(0);
    ProjectionRegistry registry(key, 2, 1);
    const auto guest = registry.issue("guest", "guest", std::nullopt, true);
    const auto driver = registry.issue("driver", "driver", std::nullopt, false, true);
    CHECK(driver.id > guest.id);
    CHECK_EQ(registry.issue("guest", "new", std::nullopt, true).id, 0ULL);
    CHECK(registry.admit(driver, "driver") == ProjectionRegistry::Admit::Allow);
}

TEST(forgedBytesWithoutTokenAreUnsigned) {
    const AdmissionKey key = testKey(0);
    ProjectionRegistry registry(key);
    registry.issue("driver", "route card");
    // Attacker mints their own id: the registry never issued it.
    ProjectionToken forged;
    forged.id = 4242;
    forged.tag = ProjectionRegistry::computeProjectionTag(
        key, kTokenVersion, forged.id, "driver", std::nullopt, kForged);
    CHECK(registry.admit(forged, kForged) == ProjectionRegistry::Admit::Unsigned);
    // Default-constructed token (id 0) never admits either.
    CHECK(registry.admit(ProjectionToken{}, kForged) == ProjectionRegistry::Admit::Unsigned);
}

TEST(tamperedBytesAreRefused) {
    ProjectionRegistry registry(testKey(0));
    ProjectionToken token = registry.issue("driver", "route card");
    std::string tampered = "route card!";
    CHECK(registry.admit(token, tampered) == ProjectionRegistry::Admit::Tampered);
    // Cross-token replay: token A's id with token B's bytes.
    ProjectionToken other = registry.issue("driver", "purchase card");
    CHECK(registry.admit(token, "purchase card") == ProjectionRegistry::Admit::Tampered);
    CHECK(registry.admit(other, "route card") == ProjectionRegistry::Admit::Tampered);
}

TEST(tamperedTagAndVersionAndDisplayAreRefused) {
    ProjectionRegistry registry(testKey(0));
    ProjectionToken token = registry.issue("driver", "route card");

    // Flip bits across first, middle, and last bytes of the 256-bit tag.
    for (size_t pos : {size_t{0}, size_t{15}, size_t{31}}) {
        ProjectionToken bad = token;
        bad.tag[pos] ^= 0x01u;
        CHECK(registry.admit(bad, "route card") == ProjectionRegistry::Admit::Tampered);
    }

    // Wrong protocol versions (including legacy v1) are rejected with no downgrade.
    for (uint32_t badVer : {0u, 1u, 3u}) {
        ProjectionToken bad = token;
        bad.version = badVer;
        CHECK(registry.admit(bad, "route card") == ProjectionRegistry::Admit::Tampered);
    }

    // Cross-display substitution is refused when expected display is supplied.
    CHECK(registry.admit(token, "route card", "driver") == ProjectionRegistry::Admit::Allow);
    CHECK(registry.admit(token, "route card", "passenger") == ProjectionRegistry::Admit::Tampered);
}

TEST(restartWithFreshKeyInvalidatesTokens) {
    ProjectionRegistry beforeRestart(testKey(0));
    ProjectionToken token = beforeRestart.issue("driver", "route card");
    ProjectionRegistry afterRestart(testKey(1));
    // Even if id 1 is issued again after restart with the same bytes, keys differ.
    afterRestart.issue("driver", "route card");
    CHECK(afterRestart.admit(token, "route card") == ProjectionRegistry::Admit::Tampered);
}

TEST(evictionFailsClosed) {
    ProjectionRegistry registry(testKey(0), 4);
    ProjectionToken first = registry.issue("driver", "one");
    registry.issue("driver", "two");
    registry.issue("driver", "three");
    registry.issue("driver", "four");
    registry.issue("driver", "five");  // Evicts "one".
    CHECK(registry.admit(first, "one") == ProjectionRegistry::Admit::Unsigned);
    ProjectionToken fresh = registry.issue("driver", "six");
    CHECK(registry.admit(fresh, "six") == ProjectionRegistry::Admit::Allow);
}

TEST(concurrentIssueAdmit) {
    // One registry is shared by every server thread: concurrent issue/admit
    // must neither crash nor lose entries (oversized capacity so no
    // eviction can explain an Unsigned).
    ProjectionRegistry registry(testKey(0), 8192);
    std::atomic<int> allowed{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t) {
        threads.emplace_back([&registry, &allowed, t]() {
            for (int i = 0; i < 500; ++i) {
                std::string bytes =
                    "thread " + std::to_string(t) + " card " + std::to_string(i);
                ProjectionToken token = registry.issue("driver", bytes);
                if (registry.admit(token, bytes) == ProjectionRegistry::Admit::Allow) {
                    ++allowed;
                }
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }
    CHECK_EQ(allowed.load(), 8 * 500);
}

TEST(perDisplayQuotasIsolateEviction) {
    // Capacity 2 per display: driving the driver partition past quota
    // evicts only driver tokens; the passenger's survive.
    ProjectionRegistry registry(testKey(0), 2);
    ProjectionToken d1 = registry.issue("driver", "d1");
    registry.issue("driver", "d2");
    ProjectionToken p1 = registry.issue("passenger", "p1");
    registry.issue("driver", "d3");  // Evicts d1, not p1.
    CHECK(registry.admit(d1, "d1") == ProjectionRegistry::Admit::Unsigned);
    CHECK(registry.admit(p1, "p1") == ProjectionRegistry::Admit::Allow);
}

TEST(newerTokenSupersedes) {
    ProjectionRegistry registry(testKey(0));
    const ProjectionRegistry::Binding state{4, 100};
    ProjectionToken first = registry.issue("driver", "v1", state);
    ProjectionToken second = registry.issue("driver", "v2", state);
    using Admit = ProjectionRegistry::Admit;
    CHECK(registry.admitBound(first, "v1", state) == Admit::Superseded);
    CHECK(registry.admitBound(second, "v2", state) == Admit::Allow);
    registry.issue("passenger", "p1", state);
    CHECK(registry.admitBound(second, "v2", state) == Admit::Allow);
    // Pure admission is timeless: no hierarchy without binding.
    CHECK(registry.admit(first, "v1") == Admit::Allow);
}

TEST(boundRejectsAChangedRevisionAndExpiredToken) {
    using Admit = ProjectionRegistry::Admit;
    ProjectionRegistry registry(testKey(0));
    const ProjectionRegistry::Binding issued{4, 100};
    const int64_t expires = issued.timeNs + kBoundTokenLifetimeNs;
    ProjectionToken token = registry.issue("driver", "dialog", issued);
    CHECK(registry.admitBound(token, "dialog", {5, 101}) == Admit::Superseded);
    CHECK(registry.admitBound(token, "dialog", {4, expires - 1}) == Admit::Allow);
    CHECK(registry.admitBound(token, "dialog", {4, expires}) == Admit::Superseded);
    CHECK(registry.admitBound(token, "dialog", {4, 99}) == Admit::Superseded);
    CHECK(registry.admit(token, "dialog") == Admit::Allow);
}

TEST(boundKeepsUnsignedAndTampered) {
    using Admit = ProjectionRegistry::Admit;
    ProjectionRegistry registry(testKey(0));
    const ProjectionRegistry::Binding state{4, 100};
    ProjectionToken token = registry.issue("driver", "card", state);
    ProjectionToken forged;
    forged.id = 4242;
    CHECK(registry.admitBound(forged, "card", state) == Admit::Unsigned);
    CHECK(registry.admitBound(token, "card!", state) == Admit::Tampered);
    ProjectionToken badTag = token;
    badTag.tag[0] ^= 1;
    CHECK(registry.admitBound(badTag, "card", state) == Admit::Tampered);
    CHECK(registry.admitBound(token, "card", state, "passenger") == Admit::Tampered);
    CHECK(!registry.displayFor(forged).has_value());
    auto found = registry.displayFor(token);
    CHECK(found.has_value());
    if (found.has_value()) {
        CHECK_EQ(*found, "driver");
    }
}

TEST(actionTokenIsSingleUseAndDistinctFromProjectionAdmission) {
    using Auth = ProjectionRegistry::ActionAuth;
    ProjectionRegistry registry(testKey(0));
    const ProjectionRegistry::Binding state{4, 100};
    const int64_t expires = state.timeNs + kBoundTokenLifetimeNs;

    // Issue a consequential action token.
    ActionToken act = registry.issueAction("driver", "purchase", "PAYMENT", "CONFIRM", state);
    CHECK_EQ(act.version, kTokenVersion);
    CHECK_EQ(act.id, 1ULL);

    // Wrong action or wrong display or tampered tag/nonce/version must be refused
    // without consuming the token.
    CHECK(registry.consumeAction(act, "driver", "cancel", state) == Auth::Tampered);
    CHECK(registry.consumeAction(act, "passenger", "purchase", state) == Auth::Tampered);
    ActionToken badTag = act;
    badTag.tag[31] ^= 0x80u;
    CHECK(registry.consumeAction(badTag, "driver", "purchase", state) == Auth::Tampered);
    ActionToken badNonce = act;
    badNonce.nonce[0] ^= 0x01u;
    CHECK(registry.consumeAction(badNonce, "driver", "purchase", state) == Auth::Tampered);
    ActionToken badVer = act;
    badVer.version = 1;
    CHECK(registry.consumeAction(badVer, "driver", "purchase", state) == Auth::Tampered);

    // State change or expiry refuses before consumption.
    CHECK(registry.consumeAction(act, "driver", "purchase",
                                 ProjectionRegistry::Binding{5, 101}) == Auth::Superseded);
    CHECK(registry.consumeAction(act, "driver", "purchase",
                                 ProjectionRegistry::Binding{4, expires}) == Auth::Superseded);

    // CONFIRM action cannot reach Allow without confirmation evidence.
    CHECK(registry.consumeAction(act, "driver", "purchase", state) == Auth::ConfirmationRequired);
    // With verified confirmation from a trusted confirmer, it consumes once and rejects duplicates.
    CHECK(registry.consumeAction(act, "driver", "purchase", state, /*confirmed=*/true) ==
          Auth::Allow);
    CHECK(registry.consumeAction(act, "driver", "purchase", state, /*confirmed=*/true) ==
          Auth::Duplicate);

    // ALLOW action consumes once without confirmation and rejects duplicates.
    ActionToken allowedAct =
        registry.issueAction("driver", "dismiss", "SAFE_NAVIGATION", "ALLOW", state);
    CHECK(registry.consumeAction(allowedAct, "driver", "dismiss", state) == Auth::Allow);
    CHECK(registry.consumeAction(allowedAct, "driver", "dismiss", state) == Auth::Duplicate);

    // Unknown action token id fails closed.
    ActionToken forged = act;
    forged.id = 9999;
    CHECK(registry.consumeAction(forged, "driver", "purchase", state) == Auth::Unsigned);
}

TEST(actionRegistryEnforcesGlobalBoundAcrossDistinctDisplays) {
    using Auth = ProjectionRegistry::ActionAuth;
    constexpr size_t kCap = 16;
    ProjectionRegistry registry(testKey(0), kCap);
    const ProjectionRegistry::Binding state{1, 100};

    // Flood 500 distinct caller-chosen display names: total stored action entries
    // must never exceed kCap, and evicted tokens must fail closed as Unsigned.
    ActionToken first =
        registry.issueAction("guest-0", "dismiss", "SAFE_NAVIGATION", "ALLOW", state);
    for (int i = 1; i < 500; ++i) {
        registry.issueAction("guest-" + std::to_string(i), "dismiss", "SAFE_NAVIGATION", "ALLOW",
                             state);
    }
    CHECK_EQ(registry.actionEntryCount(), kCap);
    CHECK(registry.consumeAction(first, "guest-0", "dismiss", state) == Auth::Unsigned);

    // Legitimate display still issues and executes cleanly after the flood.
    ActionToken legit =
        registry.issueAction("driver", "dismiss", "SAFE_NAVIGATION", "ALLOW", state);
    CHECK_EQ(registry.actionEntryCount(), kCap);
    CHECK(registry.consumeAction(legit, "driver", "dismiss", state) == Auth::Allow);
    CHECK(registry.consumeAction(legit, "driver", "dismiss", state) == Auth::Duplicate);
}

TEST(hexCodecsAreStrict) {
    AdmissionTag tag{};
    for (size_t i = 0; i < tag.size(); ++i) {
        tag[i] = static_cast<uint8_t>(i * 7 + 1);
    }
    std::string hex = tagToHex(tag);
    CHECK_EQ(hex.size(), 64u);
    AdmissionTag roundtrip{};
    CHECK(parseTagHex(hex, roundtrip));
    CHECK(roundtrip == tag);

    // Uppercase, 0x prefix, short, long, non-hex all rejected.
    std::string upper = hex;
    for (char& c : upper) {
        if (c >= 'a' && c <= 'f') {
            c = static_cast<char>(c - 'a' + 'A');
        }
    }
    CHECK(!parseTagHex(upper, roundtrip));
    CHECK(!parseTagHex("0x" + hex.substr(2), roundtrip));
    CHECK(!parseTagHex(hex.substr(0, 63), roundtrip));
    CHECK(!parseTagHex(hex + "0", roundtrip));
    CHECK(!parseTagHex(std::string(64, 'g'), roundtrip));

    ActionNonce nonce = testNonce();
    std::string nhex = nonceToHex(nonce);
    CHECK_EQ(nhex.size(), 32u);
    ActionNonce nround{};
    CHECK(parseNonceHex(nhex, nround));
    CHECK(nround == nonce);
    CHECK(!parseNonceHex(nhex.substr(0, 30), nround));
}

TEST(reasonStringsMatchWireSchema) {
    using Admit = ProjectionRegistry::Admit;
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Allow)), "allow");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Unsigned)), "unsigned-projection");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Tampered)), "projection-tampered");
    CHECK_EQ(std::string(ProjectionRegistry::reason(Admit::Superseded)), "superseded-state");

    using Auth = ProjectionRegistry::ActionAuth;
    CHECK_EQ(std::string(ProjectionRegistry::actionReason(Auth::Allow)), "allow");
    CHECK_EQ(std::string(ProjectionRegistry::actionReason(Auth::Unsigned)), "unsigned-action");
    CHECK_EQ(std::string(ProjectionRegistry::actionReason(Auth::Tampered)), "action-tampered");
    CHECK_EQ(std::string(ProjectionRegistry::actionReason(Auth::Duplicate)), "duplicate-action");
    CHECK_EQ(std::string(ProjectionRegistry::actionReason(Auth::Superseded)), "superseded-state");
    CHECK_EQ(std::string(ProjectionRegistry::actionReason(Auth::ConfirmationRequired)),
             "confirmation-required");
}

A2UI_TEST_MAIN()
