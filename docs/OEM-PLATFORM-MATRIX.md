# Target OEM platform matrix (Google built-in brands)

Source list: makes/models at weather.dart.art (17 brands, 7 platform groups).
Researched 2026-11-27. Confidence: confirmed (primary/vendor press),
reported (reputable press), inferred (reference-design fit), unknown.

## Matrix

| Group | Brands | Guest | Safety RTOS | Hypervisor | SoC | Fit |
|---|---|---|---|---|---|---|
| Volvo/Geely | Volvo, Polestar | AAOS (HaleyTek) | QNX (reported) | QNX Hyp (inferred) | Snapdragon (confirmed) | T1 reference |
| GM Ultifi | Chevy, GMC, Cadillac, Buick | AAOS alongside | Red Hat IV-OS Linux (confirmed) | unknown (Digital Chassis ref) | Snapdragon Cockpit Gen3 (confirmed) | T2 — Linux backend fits |
| Alliance | Renault, Nissan, Infiniti, Mitsu, Alpine | AAOS alliance-wide; Ampere SDV 2026 | unknown | unknown | Snapdragon Digital Chassis (confirmed) | T1-likely, unconfirmed |
| Honda | Honda, Acura | AAOS+GAS | QNX (reported supplier) | unknown | Snapdragon (reported) | T1-likely |
| Ford | Ford, Lincoln | AAOS (Panasonic DX) | QNX legacy/cluster | unknown | Snapdragon (inferred via Panasonic) | mixed, unconfirmed |
| Mazda | Mazda | Google built-in (CX-5 26) | unknown | unknown | unknown | AGL-guest case |
| BYD | BYD | dual-stack: DiLink AOSP + Google built-in (EU 25+) | in-house | unknown | Snapdragon 6xx (reported) | T3; DiLink takes the guest SDK |

## Key findings

- Volvo/Polestar is the T1 reference customer: HaleyTek (Volvo Cars
  subsidiary) builds Android infotainment on a QNX cockpit platform, on
  Snapdragon — exactly the a2ui-qnx architecture (BlackBerry/Zacks
  reporting; BlackBerry/Google/Qualcomm VIRTIO reference).
- GM is the Linux-backend customer: Ultifi pairs AAOS with functional-
  safety certified Red Hat In-Vehicle OS (Linux). No QNX in that path —
  the S2 Linux backend is what makes GM addressable.
- AGL is production (Toyota/Lexus since 2018, 2026 refresh; Subaru, Mazda,
  Mercedes vans integrating) with Ford/Honda/Mitsubishi/Nissan/Suzuki as
  members — the AGL *guest* under a safety hypervisor is a clean T1/T2
  story across half the matrix.
- Wind River plays via Helix Virtualization + VxWorks/Linux on Samsung
  Exynos Auto V920 (2023 collab); no named OEM production win found.
- QNX is a named trusted supplier at BMW, Ford, GM, Honda, Toyota
  (cockpits/ADAS, per BlackBerry) — the QNX backend stays relevant even
  where the guest is AAOS-only.

## What this scopes (phase 2)

Priority order falls out of the matrix; the first two landed: S2 Linux
backend DONE (`a2uid-linux` daemon, GM T2 + AGL host/guest validation),
S4 portable guest framing DONE (one core; Python + Qt/C++ SDKs proven,
Java `a2ui-guest-client` covers AAOS — no Kotlin client ships). Left:
S1 packaging, then VxWorks shim last (interface-only until toolchain
access). QNX stays the T1 reference backend and is not touched
behaviorally.
