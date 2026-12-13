#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Asserts the C++ gates still detect the defects they exist to detect.

Port of aaos-car-libs/scripts/check-gate-sensitivity.py for the CMake/ctest
tree: each mutation is applied, its test binary is rebuilt and run, and the
run must fail. Sources restore from byte copies, never `git checkout`.

Usage:
  scripts/check-gate-sensitivity.py [--list] [--check-registry] [--build-dir DIR]

Exit codes: 0 every mutation detected, 1 a mutation went undetected,
2 could not be run.
"""

import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# Floor = the registry's size, so deleting a mutation is a visible edit.
MINIMUM_MUTATIONS = 47

# (name, relpath, old source (must match exactly once), new source, test binary)
MUTATIONS = [
    (
        "fully-restricted composite check inverted",
        "core/restriction_policy.cc",
        "    if ((activeRestrictions & kFullyRestricted) == kFullyRestricted) {",
        "    if ((activeRestrictions & kFullyRestricted) != kFullyRestricted) {",
        "test_restriction_policy",
    ),
    (
        "NO_VIDEO keeps video pixels",
        "core/restriction_policy.cc",
        "    if (isSet(activeRestrictions, kNoVideo)) {\n"
        "        // AudioPlayer deliberately survives: audio is not a visual\n"
        "        // distraction, and muting it is not what this restriction asks for.\n"
        "        allowed.reset(indexOf(ComponentType::Video));\n"
        "    }",
        "    if (isSet(activeRestrictions, kNoVideo)) {\n"
        "        // AudioPlayer deliberately survives: audio is not a visual\n"
        "        // distraction, and muting it is not what this restriction asks for.\n"
        "    }",
        "test_restriction_policy",
    ),
    (
        "NO_KEYBOARD keeps the text field",
        "core/restriction_policy.cc",
        "    if (isSet(activeRestrictions, kNoKeyboard)) {\n"
        "        allowed.reset(indexOf(ComponentType::TextField));",
        "    if (isSet(activeRestrictions, kNoKeyboard)) {\n"
        "        allowed.set(indexOf(ComponentType::TextField));",
        "test_restriction_policy",
    ),
    (
        "untrusted readings fail open",
        "core/action_policy.cc",
        "        return decideAction(actionClass, kFullyRestricted, true);",
        "        return Decision::Allow;",
        "test_action_policy",
    ),
    (
        "parked consequential actions allow without asking",
        "core/action_policy.cc",
        "        return isAtLeast(actionClass, ActionClass::Consequential) ? Decision::Confirm\n"
        "                                                                  : Decision::Allow;",
        "        return isAtLeast(actionClass, ActionClass::Consequential) ? Decision::Allow\n"
        "                                                                  : Decision::Allow;",
        "test_action_policy",
    ),
    (
        "destructive actions allow in motion",
        "core/action_policy.cc",
        "        case ActionClass::Consequential:\n"
        "        case ActionClass::Destructive:\n"
        "            // Not CONFIRM. A future class must fail closed the same way, so\n"
        "            // keep the default arm on REFUSE rather than enumerating.\n"
        "        default:\n"
        "            return Decision::Refuse;",
        "        case ActionClass::Consequential:\n"
        "        case ActionClass::Destructive:\n"
        "            // Not CONFIRM. A future class must fail closed the same way, so\n"
        "            // keep the default arm on REFUSE rather than enumerating.\n"
        "        default:\n"
        "            return Decision::Allow;",
        "test_action_policy",
    ),
    (
        "purchase classified safe",
        "core/action_registry.cc",
        '{"purchase", ActionClass::Consequential},',
        '{"purchase", ActionClass::Safe},',
        "test_action_policy",
    ),
    (
        "unknown actions classified safe",
        "core/action_registry.cc",
        "    ActionClass fromTable = ActionClass::Destructive;",
        "    ActionClass fromTable = ActionClass::Safe;",
        "test_action_policy",
    ),
    (
        "fail-closed limits go unlimited",
        "core/value_limits.cc",
        "    return ValueLimits(kFailClosedStringLength, kFailClosedContentItems, kFailClosedContentDepth);",
        "    return ValueLimits(kUnlimited, kUnlimited, kUnlimited);",
        "test_value_limits",
    ),
    (
        "zero vehicle budgets pass through unsanitised",
        "core/value_limits.cc",
        "    return vehicleValue > 0 ? vehicleValue : conservativeFallback;",
        "    return vehicleValue >= 0 ? vehicleValue : conservativeFallback;",
        "test_value_limits",
    ),
    (
        "trust branches swapped at the endpoint",
        "core/endpoint.cc",
        "    if (request.snapshot.trustworthy) {\n"
        "        allowed = allowedComponents(request.snapshot.mask);",
        "    if (!request.snapshot.trustworthy) {\n"
        "        allowed = allowedComponents(request.snapshot.mask);",
        "test_endpoint",
    ),
    (
        "v1.0 version string no longer dispatches",
        "core/endpoint.cc",
        '} else if (request.version == "1.0") {',
        '} else if (request.version == "1.1") {',
        "test_endpoint",
    ),
    (
        "negative masks accepted",
        "core/endpoint.cc",
        "        if (wideMask < 0 || wideMask > 2147483647LL) {\n"
        '            throw ProtocolException(ProtocolCategory::Malformed, "snapshot.mask out of range");\n'
        "        }",
        "        if (false) {\n"
        "        }",
        "test_endpoint",
    ),
    (
        "admit allows forged projections",
        "core/endpoint.cc",
        "            admit = ctx.registry->admit(request.token, request.projectionBytes, expectedDisplay);",
        "            admit = ProjectionRegistry::Admit::Allow;",
        "test_endpoint",
    ),
    (
        "stale readings never expire",
        "core/signal_registry.cc",
        "    int64_t effectiveStaleness =\n"
        "        entry.maxStalenessNs > 0 ? entry.maxStalenessNs : kDefaultMaxStalenessNs;",
        "    int64_t effectiveStaleness = INT64_MAX;",
        "test_signal_registry",
    ),
    (
        "zero-bit CAN rule accepted",
        "ports/adapters/can_map.cc",
        "(hasBits && (bits < 1 || bits > 255))",
        "(hasBits && (bits < 0 || bits > 255))",
        "test_can_map",
    ),
    (
        "negative staleness accepted",
        "ports/signal_parse.cc",
        '            !optInt("maxDepth", maxDepth) || !optInt("maxStalenessMs", staleMs) || staleMs < 0) {',
        '            !optInt("maxDepth", maxDepth) || !optInt("maxStalenessMs", staleMs)) {',
        "test_signal_parse",
    ),
    (
        "unknown wire fields slide past",
        "core/endpoint.cc",
        '            throw ProtocolException(ProtocolCategory::Malformed,\n'
        '                                    "unknown request field: " + key);',
        "            continue;",
        "test_endpoint",
    ),
    (
        "duplicate JSON keys accepted",
        "core/bounded_json.cc",
        '        if (!top.keys.insert(v).second) {\n'
        '            return fail("duplicate key");\n'
        "        }",
        "        if (!top.keys.insert(v).second) {\n"
        "            return true;\n"
        "        }",
        "test_bounded_json",
    ),
    (
        "JSON depth unenforced",
        "core/bounded_json.cc",
        "        if (stack_.size() >= limits_.maxDepth) {",
        "        if (false) {",
        "test_bounded_json",
    ),
    (
        "JSON node budget unenforced",
        "core/bounded_json.cc",
        "        if (++nodes_ > limits_.maxNodes) {",
        "        if (false && (++nodes_ > limits_.maxNodes)) {",
        "test_bounded_json",
    ),
    (
        "wide integers accepted",
        "core/bounded_json.cc",
        "        if (v < std::numeric_limits<int32_t>::min() ||\n"
        "            v > std::numeric_limits<int32_t>::max()) {",
        "        if (false) {",
        "test_bounded_json",
    ),
    (
        "long strings accepted",
        "core/bounded_json.cc",
        "        if (v.size() > limits_.maxStringBytes) {\n"
        '            return fail("string too long");',
        "        if (false) {",
        "test_bounded_json",
    ),
    (
        "protocol version negotiation bypassed",
        "core/message_processor.cc",
        "    if (acceptedVersions_.find(message.version) == acceptedVersions_.end()) {",
        "    if (false) {",
        "test_message_processor",
    ),
    (
        "binder null checks removed",
        "core/display_binder.cc",
        "    if (!reader_ || !outcome_) {",
        "    if (false) {",
        "test_message_processor",
    ),
    (
        "trimming reduced to NUL only",
        "core/text_util.cc",
        "    return static_cast<unsigned char>(c) <= 0x20;",
        "    return c == '\\0';",
        "test_pruner",
    ),
    (
        "component repeat detection removed",
        "core/surface.cc",
        "    if (!seen.insert(id).second) {",
        "    if (false) {",
        "test_surface",
    ),
    (
        "projection depth cap removed",
        "core/surface.cc",
        "    if (depth > kMaxProjectionDepth) {",
        "        if (false) {",
        "test_surface",
    ),
    (
        "unknown child reference skipped silently",
        "core/surface.cc",
        "        if (child == nullptr) {\n"
        "            throw ProtocolException(ProtocolCategory::Integrity,\n"
        '                                    "component " + id + " references unknown child " +\n'
        "                                        childId.dump());\n"
        "        }",
        "        if (child == nullptr) {\n"
        "            continue;\n"
        "        }",
        "test_surface",
    ),
    (
        "voice phrase dropped from projection",
        "core/endpoint.cc",
        "    if (auto voice = component.voicePhrase(); voice.has_value()) {\n"
        '        out["voicePhrase"] = *voice;\n'
        "    }",
        "    if (false) {\n"
        "    }",
        "test_endpoint",
    ),
    (
        "catalogId null rejected on v1.0 again",
        "core/endpoint.cc",
        "        if (wire[\"catalogId\"].is_null()) {",
        "        if (false) {",
        "test_endpoint",
    ),
    (
        "projection partition ceiling permits an extra partition",
        "core/projection_registry.cc",
        "if (partitions_.size() == displays_) {",
        "if (partitions_.size() > displays_) {",
        "test_projection_registry",
    ),
    (
        "untrusted projections may evict trusted partitions",
        "core/projection_registry.cc",
        "if (it->second.trusted && !trustedDisplay && !protectedDisplay) {",
        "if (it->second.trusted && !trustedDisplay && displays_ == 0) {",
        "test_projection_registry",
    ),
    (
        "same UID can occupy all Linux connection slots",
        "ports/serve_transaction.cc",
        ": peer >= 0         ? limits.perUid",
        ": peer >= 0         ? limits.total",
        "test_serve_guards",
    ),
    (
        "guest UIDs can consume the private reserve",
        "ports/serve_transaction.cc",
        "state.live - priorityLive >= limits.total - limits.total / 4",
        "state.live - priorityLive >= limits.total",
        "test_serve_guards",
    ),
    (
        "an effective UID can occupy all QNX OCB slots",
        "ports/transaction_server.h",
        "++used >= perPrincipal_",
        "++used > perPrincipal_",
        "test_serve_guards",
    ),
    (
        "a delivered guest display evicts the reserved partition",
        "core/projection_registry.cc",
        "if (it->second.reserved) {",
        "if (it->second.reserved && !trustedDisplay) {",
        "test_projection_registry",
    ),
    (
        "partial reads restart the I/O deadline",
        "ports/fd_stream.cc",
        "pollFor(fd_, POLLIN, deadline)",
        "pollFor(fd_, POLLIN, deadlineAfter(timeoutMs_ > 0 ? timeoutMs_ : "
        "(deadline == Clock::time_point::max() ? -1 : 1)))",
        "test_serve_guards",
    ),
    (
        "pending transactions admit a slot beyond their limit",
        "ports/transaction_server.h",
        "if (slots_.size() >= capacity_) {",
        "if (slots_.size() > capacity_) {",
        "test_serve_guards",
    ),
    (
        "failed audit rotation allows the live log to exceed its cap",
        "ports/verdict_log.cc",
        "&& !rotate())))",
        "&& (rotate(), false))))",
        "test_verdict_log",
    ),
    (
        "queued audit logs retain guest identifiers",
        "ports/verdict_log.cc",
        "formatLine(requestText, replyText, capacity_ != 0)",
        "formatLine(requestText, replyText, false)",
        "test_verdict_log",
    ),
    (
        "a full signal acknowledgment queue blocks intake",
        "ports/linux/signal_intake.cc",
        "sendto(fd, ack.data(), ack.size(), MSG_DONTWAIT,",
        "sendto(fd, ack.data(), ack.size(), 0,",
        "test_signal_intake",
    ),
    (
        "projection MAC tag verification bypassed",
        "core/projection_registry.cc",
        "               crypto_verify32(token.tag.data(), entry.tag.data()) |\n"
        "               crypto_verify32(entry.tag.data(), expected.data());\n"
        "    return diff == 0 ? Admit::Allow : Admit::Tampered;",
        "               crypto_verify32(token.tag.data(), entry.tag.data()) |\n"
        "               crypto_verify32(entry.tag.data(), expected.data());\n"
        "    (void)diff;\n"
        "    return Admit::Allow;",
        "test_projection_registry",
    ),
    (
        "legacy token version downgrade accepted",
        "core/endpoint.cc",
        "    if (v != static_cast<int64_t>(kTokenVersion)) {\n"
        "        throw ProtocolException(ProtocolCategory::Malformed,\n"
        '                                std::string(label) + ".v unsupported version (v2 required)");\n'
        "    }",
        "    (void)v;",
        "test_endpoint",
    ),
    (
        "cross-display bound admission allowed",
        "core/projection_registry.cc",
        "    std::string_view authDisplay = expectedDisplay.value_or(display);\n"
        "    AdmissionTag expected = computeProjectionTag(activeKey(), token.version, token.id, authDisplay,\n"
        "                                                 entry.binding, projection);\n"
        "    int diff = (token.version != kTokenVersion ? 1 : 0) |\n"
        "               (expectedDisplay.has_value() && *expectedDisplay != display ? 1 : 0) |\n"
        "               crypto_verify32(token.tag.data(), entry.tag.data()) |\n"
        "               crypto_verify32(entry.tag.data(), expected.data());\n"
        "    if (diff != 0) {\n"
        "        return Admit::Tampered;\n"
        "    }\n"
        "    if (!entry.binding || token.id != entry.partition->second.ids.back() ||",
        "    (void)expectedDisplay;\n"
        "    std::string_view authDisplay = display;\n"
        "    AdmissionTag expected = computeProjectionTag(activeKey(), token.version, token.id, authDisplay,\n"
        "                                                 entry.binding, projection);\n"
        "    int diff = (token.version != kTokenVersion ? 1 : 0) |\n"
        "               crypto_verify32(token.tag.data(), entry.tag.data()) |\n"
        "               crypto_verify32(entry.tag.data(), expected.data());\n"
        "    if (diff != 0) {\n"
        "        return Admit::Tampered;\n"
        "    }\n"
        "    if (!entry.binding || token.id != entry.partition->second.ids.back() ||",
        "test_projection_registry",
    ),
    (
        "duplicate consequential action execution allowed",
        "core/projection_registry.cc",
        "    if (entry.consumed) {\n"
        "        return ActionAuth::Duplicate;\n"
        "    }",
        "    if (false && entry.consumed) {\n"
        "        return ActionAuth::Duplicate;\n"
        "    }",
        "test_projection_registry",
    ),
    (
        "CONFIRM action executes without confirmation evidence",
        "core/projection_registry.cc",
        '    if (entry.decision == "CONFIRM" && !confirmed) {\n'
        "        return ActionAuth::ConfirmationRequired;\n"
        "    }",
        '    if (false && entry.decision == "CONFIRM" && !confirmed) {\n'
        "        return ActionAuth::ConfirmationRequired;\n"
        "    }",
        "test_projection_registry",
    ),
]


def run(cmd: list[str], cwd: pathlib.Path) -> int:
    proc = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return proc.returncode


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--check-registry", action="store_true")
    parser.add_argument("--build-dir", default="build")
    args = parser.parse_args()

    if args.list:
        for name, rel, *_ in MUTATIONS:
            print(f"  {name}\n      {rel}")
        return 0

    if len(MUTATIONS) < MINIMUM_MUTATIONS:
        print(f"INDETERMINATE: {len(MUTATIONS)} registered, floor is "
              f"{MINIMUM_MUTATIONS}", file=sys.stderr)
        return 2
    names = [name for name, *_ in MUTATIONS]
    if len(set(names)) != len(names):
        print("INDETERMINATE: duplicate mutation names", file=sys.stderr)
        return 2

    problems = []
    for name, rel, old, _new, _binary in MUTATIONS:
        text = (ROOT / rel).read_text(encoding="utf-8")
        if text.count(old) != 1:
            problems.append(f"{name}: anchor matches {text.count(old)}x in {rel}")
    if problems:
        print("INDETERMINATE: anchor drift:", file=sys.stderr)
        for problem in problems:
            print(f"  {problem}", file=sys.stderr)
        return 2
    print(f"  registry  {len(MUTATIONS)} mutations, anchors exact-once")
    if args.check_registry:
        return 0

    build = ROOT / args.build_dir
    if not (build / "CMakeCache.txt").is_file():
        print(f"INDETERMINATE: {build} is not configured "
              "(cmake -S . -B build first)", file=sys.stderr)
        return 2

    undetected = []
    for name, rel, old, new, binary in MUTATIONS:
        target = ROOT / rel
        original = target.read_bytes()
        try:
            target.write_text(target.read_text(encoding="utf-8").replace(old, new, 1),
                              encoding="utf-8")
            if run(["cmake", "--build", str(build), "--target", binary],
                   ROOT) != 0:
                print(f"  INDETERMINATE {name}: mutant does not build")
                return 2
            exe = build / "tests" / binary
            detected = run([str(exe)], ROOT) != 0
            print(f"  {'detected' if detected else 'UNDETECTED'} {name}")
            if not detected:
                undetected.append(name)
        finally:
            target.write_bytes(original)
    # Leave the tree built from clean sources. Clean first: rapid
    # edit/restore cycles can confuse make's freshness checks badly enough
    # to link a stale mutant object into the "clean" tree (observed).
    run(["cmake", "--build", str(build), "--clean-first"], ROOT)
    if undetected:
        print(f"FAIL: {len(undetected)} undetected mutation(s)", file=sys.stderr)
        return 1
    print(f"OK: all {len(MUTATIONS)} mutations detected")
    return 0


if __name__ == "__main__":
    sys.exit(main())
