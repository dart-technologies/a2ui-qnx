# Security Policy

## Reporting a vulnerability

Please report security issues privately to **m@dart.art** with the subject
prefix `a2ui-qnx security:`. Include the affected commit SHA, a description of
the behavior, and a reproduction against the Linux or QEMU reference
environment if possible. Do not open public issues for undisclosed
vulnerabilities.

We aim to acknowledge reports within 7 days. This is a small research project;
there is no bug bounty.

## Supported versions

Only the latest commit on `main` is supported. This repository is a reference
implementation built for the QNX Global Hackathon; it does not ship versioned
releases with backported fixes. If you embed this code, pin a commit, track
`main`, and re-run the conformance vectors in `vectors/` and the test suite
(`tests/`) after every update.

## Trust assumptions

This runtime is designed around explicit trust boundaries:

- The **vehicle-context snapshot producer** is trusted. The daemon fails
  closed when readings are missing, expired, or malformed, but it cannot
  defend against a trusted producer that is itself compromised.
- The **display binding** is trusted: admission tokens authorize projection
  to a specific display identity, not to a principal with arbitrary intent.
- The **guest/renderer channel is untrusted**. All surface input is treated
  as adversarial: bounded sizes, strict schema validation, fail-closed
  defaults. Guard scenarios are documented in
  `docs/GUARD-SECURITY-SCENARIOS.md`.

## Prototype limitations — read before relying on this code

- **Not production software.** No ASIL certification, no real-vehicle
  validation, and no evaluation on production QNX hardware targets has been
  performed or claimed. Evidence is from QEMU x86_64 (TCG) and Linux hosts.
- Admission tokens in this baseline are integrity checksums for accidental
  corruption and replay-resistant display binding within a trust domain —
  they are not a cryptographic authentication mechanism. Treat the token
  seam as inside the trusted computing base, or evaluate the hardened
  development line before embedding.
- Vehicle state in demonstrations is simulated. Linux runtime results and
  QNX runtime results are measured separately; the integrated AAOS↔QNX path
  is exercised over documented test seams, not a production vehicle bus.

## Scope

In scope: memory-safety or correctness defects in `core/`, `ports/`, and
`qnx/`; admission/token bypass; fail-open behavior violating documented
policy; privilege or filesystem escapes of the daemon beyond its documented
needs; supply-chain tampering of vendored dependencies (`THIRD-PARTY.md`
pins hashes).

Out of scope: vulnerabilities in the QNX SDP itself, QEMU, or vendor SDKs;
attacks requiring a compromised trusted signal producer; denial of service
against demo-only listeners; issues in documentation-only tooling such as
the video renderer.
