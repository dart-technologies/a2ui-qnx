# Frozen assurance discrepancy ledger (T2)

The wire spec does not choose a winning representation for any of the three families. All six QNX native-subset non-passes are F1, not a fourth mismatch family. No frozen expectations were changed.

## Evidence and counts

- [Portable frozen results](results/final_results.json): **2,312 evaluations, 102 oracle mismatches, 114 AAOS/daemon pairwise parity divergences**. Of the 102 mismatches, 52 are held-out (44 F1, 8 F2). The evidence is from the AAOS JVM model at `8205e0ed86ed62adc6a333929535a3de7d236172` and Linux daemon at `d0cd497c503cbcf7cf58e9f7a129fd6c4aaa5e78` (bound and unbound).
- [Native frozen subset](results/final_qnx_native.json): **58/64 passed** at QNX revision `7b4b44a6d8172af4e27bc87cde37d2f0c1cf8ed6`, using QNX SDP 8.0 guest binaries in x86_64 QEMU. These counts are separate from the portable results and from native DICE equivalence and stock endpoint suites. A common-revision rerun was not performed.
- The counts below come from comparing the JSON reply objects in each recorded row: `expected` vs `actual` for oracle mismatches, `aaos` vs `qnx` for parity. The harness compares AAOS with each daemon configuration separately ([`assurance/run_assurance.py:183–198`](run_assurance.py#L183-L198)). These are semantic comparisons, not raw wire-byte comparisons or real-vehicle evidence.

| Disjoint bucket | Portable oracle mismatches | Portable parity divergences | Native oracle mismatches |
|---|---:|---:|---:|
| F1 only: title fallback serialized as `voicePhrase` | 94 | 88 | 6 |
| F2 only: Unicode string truncation | 8 | 16 | 0 |
| F3 only: unknown-action class label | 0 | 4 | 0 |
| F1 + F3: both fields differ in one row | 0 | 6 | 0 |
| Unclassified | 0 | 0 | 0 |
| **Total** | **102** | **114** | **6** |

Counting by family membership rather than disjoint bucket gives **94 F1 parity rows and 10 F3 parity rows**, with six in both. The plan's 88 is F1-only; attributing all ten unknown-action rows to F3 gives the same 114 total, but hides the six rows that also change `voicePhrase`. Fixing only one field would not clear those six parity rows.

**Decision impact:** All 102 portable oracle mismatches, 114 parity divergences and six native misses are drive replies with identical `decisions` maps on both sides. None contains an admission verdict or error category, so there is no `admit` or error-class delta in these rows; they are not admission or error tests. F3 changes an **action class label**, not an error class. The evidence does not establish equivalence of rendering, speech dispatch, or other behavior outside these recorded fields.

## F1 — `voicePhrase` fallback (R1)

**Classification:** Representational/serialization difference under a contract ambiguity. **Spec verdict: silent; contract clarification first.**

- **Count and example:** 94 oracle mismatches (36 action, 58 DICE; 47 per daemon configuration), 88 F1-only parity rows plus six shared with F3. In `dice-Video-purchase` / `0x0` / `qnx-linux-unbound`, the oracle omits `projection.children[1].voicePhrase`; the daemon adds `"Errand follow-up"`, the component title. Both report `feature: CONFIRM`. The expected key is **absent** in all 94, not `""` as stated in the plan.
- **Why the spec does not settle it:** [`docs/WIRE-SCHEMA.md:7–23`](../docs/WIRE-SCHEMA.md#L7-L23) specifies a `projection` object, but not whether a projected phrase must be declared-only, effective, or omitted when undeclared. [Lines 49–60](../docs/WIRE-SCHEMA.md#L49-L60) require forwarding the issued projection bytes verbatim for admission, not synthesizing a particular phrase. The frozen oracle includes a resolved field if present ([`assurance/oracle.py:139–143`](oracle.py#L139-L143)) and materializes a fallback in the limited-string path ([lines 174–184](oracle.py#L174-L184)). The JVM adapter emits the declared field only, omitting null ([`assurance/aaos_eval_cli/AaosPolicyEval.java:106–128`](aaos_eval_cli/AaosPolicyEval.java#L106-L128)); the daemon serializer uses the effective accessor ([`core/endpoint.cc:76–82`](../core/endpoint.cc#L76-L82), [`core/component.cc:8–16`](../core/component.cc#L8-L16)). Those sources explain the observed difference, not a wire requirement.
- **R1:** Do not ship a change to emit `""` or omit the fallback solely to satisfy the frozen oracle. Define and version the projection rule first, distinguishing undeclared, explicitly empty, and effective title fallback, including the limited-string path. Preserve the issued-bytes admission rule.

## F2 — Unicode truncation (R2)

**Classification:** Contract ambiguity in projected text. **Spec verdict: silent; contract clarification first.**

- **Count and example:** Eight AAOS-model oracle mismatches and 16 pairwise parity rows, from `ho-unicode-3`, `ho-unicode-7`, `ho-unicode-8`, and `ho-unicode-9` at `0x4` and `0x24`. In `ho-unicode-3` / `0x4`, the oracle and daemon return `"🚗🚕…"` for title and subtitle; AAOS returns `"🚗…"`. Both report `root: ALLOW`. F2 also affects the length-limited phrase in `ho-unicode-8`; that is a truncation delta, not F1.
- **Why the spec does not settle it:** [`docs/WIRE-SCHEMA.md:31–43`](../docs/WIRE-SCHEMA.md#L31-L43) names `maxString` but sets no unit or truncation boundary. The [vendored catalog vectors, lines 16–36](../vectors/a2ui-automotive/conformance/automotive.yaml#L16-L36) specify component pruning, not value truncation. The [pinned AAOS catalog README, lines 48–57](https://github.com/dart-technologies/aaos-car-libs/blob/8205e0ed86ed62adc6a333929535a3de7d236172/a2ui-automotive/README.md#L48-L57) likewise places value limits outside the A2UI prune contract. The frozen oracle and daemon count Unicode scalars for valid text, **not grapheme clusters** ([`assurance/oracle.py:155–158`](oracle.py#L155-L158), [`core/text_util.cc:57–80`](../core/text_util.cc#L57-L80)). The pinned AAOS clamp is in [`A2uiPruner.java:132–151`](https://github.com/dart-technologies/aaos-car-libs/blob/8205e0ed86ed62adc6a333929535a3de7d236172/a2ui-model/src/main/java/art/dart/a2ui/policy/A2uiPruner.java#L132-L151), not `A2uiSurface`: it counts UTF-16 code units without splitting a surrogate pair.
- **R2:** Defer an AAOS unit change until a versioned contract specifies a unit, boundary handling and whether the ellipsis counts against the budget. Do not treat scalar counting and grapheme segmentation as interchangeable.

## F3 — Unknown-action class label (R3)

**Classification:** Profile-specific action-class representation under a contract ambiguity. **Spec verdict: silent on a common fallback; contract clarification first.**

- **Count and example:** Zero oracle mismatches and ten pairwise parity rows, all for `ho-upgrade-makes-bookings` (five readings × two daemon configurations). At `0x1ff` with `qnx-linux-unbound`, AAOS reports `classes.root: CONSEQUENTIAL`, the daemon reports `DESTRUCTIVE`, and both report `root: REFUSE`. The oracle expects each label for its own profile. The `0x0`, `0x8` and `0x10` readings also exhibit F1 on each daemon configuration.
- **Why the spec does not settle it:** [`docs/WIRE-SCHEMA.md:16–23`](../docs/WIRE-SCHEMA.md#L16-L23) includes a `classes` map; [`schemas/action-classes-v1.json:4–16`](../schemas/action-classes-v1.json#L4-L16) defines valid labels for an OEM override table, not an unknown-action fallback. The [pinned AAOS architecture, lines 36–49](https://github.com/dart-technologies/aaos-car-libs/blob/8205e0ed86ed62adc6a333929535a3de7d236172/docs/ARCHITECTURE.md#L36-L49) documents different generic/demo and trusted/live defaults; it does not impose a common wire label. [`assurance/oracle.py:91–101`](oracle.py#L91-L101) explicitly models both profiles.
- **R3:** Document the ambiguity rather than aligning the tables. If a common label is required, version the unknown-action semantics and specify profile scope while retaining fail-closed handling for untrusted/unknown actions.

## Native misses — confirmed F1 (R1 / T5)

In [`assurance/results/final_qnx_native.json:4684–4721`](results/final_qnx_native.json#L4684-L4721), the frozen subset records 29 passes and three misses per seam. Inspecting both seams' evaluation rows shows the same sole delta: `dice-Video-purchase` adds `projection.children[1].voicePhrase: "Errand follow-up"` where the oracle omits the key. On each seam, `0x0` reports `feature: CONFIRM` on both sides, and `0x8` and `0x40` report `feature: REFUSE` on both sides. No native parity count is added to the portable AAOS/daemon comparison.

**Classification and spec verdict:** F1 representation difference, not evidence of a seam-specific defect. [`docs/WIRE-SCHEMA.md:80–85`](../docs/WIRE-SCHEMA.md#L80-L85) requires byte-identical daemon replies for the same request and registry state; it does not select the projection content. The recorded semantic rows show the same discrepancy across seams; raw byte parity for the subset is unverified here. Apply the R1 recommendation to both seams and use T5 to recheck them at the release snapshot.

Machine-readable companion: [`discrepancy_ledger.json`](discrepancy_ledger.json).
