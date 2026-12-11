# BOTOPIA continuous-assurance evidence index

This index covers the eleven listed changes verified as merged into `botopia` on December 11, 2026. Merge times are UTC. **PR** runs are pre-merge; **push** runs were recorded on the listed merge commit. Test counts link to the job that reported them; Outpost and PR-reported checks are identified separately. A skipped or canceled workflow is not a passing test.

## aaos-car-libs

For #94–#97 the successful PR **CI** run passed Build & JVM tests, Android lint, Python tests, Hygiene, and SBOM. The separate Dependabot workflow did not run tests.

| Merged PR | Merge commit / time (UTC) | Actions runs and conclusions | Recorded test results |
| --- | --- | --- | --- |
| [#93 BOTOPIA: winter-commute fixture and Host B native onboarding](https://github.com/dart-technologies/aaos-car-libs/pull/93) | `38bbb3ffaff1d40352c87a8df32ec4e84a460368` / 2026-12-11 17:51:33 | PR [Dependabot: skipped](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48839878730); no PR or merge-commit test workflow ran. | PR reports Host B 175/175 and model 299/299 JVM tests; separate Linux UDS fixture admitted the projection at masks 0 → 511 → 0. Host B admission was an offline stand-in. |
| [#94 Host B: framed policy-service client and fail-closed render gate](https://github.com/dart-technologies/aaos-car-libs/pull/94) | `c718b5c2a8f84d6de494d76f56a9660acfa9f56f` / 2026-12-11 18:25:56 | PR [CI: success](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48845371190), [Dependabot: skipped](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48845371287); push [CI: canceled](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48847195555) (Build & JVM tests canceled). | PR [JVM gate: 13 suites, 1,006 tests, all agree](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48845371190/job/150196165323); [ledger](https://github.com/dart-technologies/aaos-car-libs/blob/c718b5c2a8f84d6de494d76f56a9660acfa9f56f/docs/gate-counts.tsv) includes 186 Host B tests. PR reports emulator admission, loss, refusal and reauthorization checks, not a live daemon transaction. |
| [#95 ci: run Gradle CI on botopia pushes and PRs](https://github.com/dart-technologies/aaos-car-libs/pull/95) | `157a0a81cc378d313bf2c667d0c7a84a24038fb8` / 2026-12-11 18:06:51 | PR [CI: success](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48842673513), [Dependabot: skipped](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48842673628); push [CI: success](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48843713546). | [PR](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48842673513/job/150186574072) and [push](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48843713546/job/150190270278) JVM gates: 13 suites, 995 tests, all agree. [Ledger](https://github.com/dart-technologies/aaos-car-libs/blob/157a0a81cc378d313bf2c667d0c7a84a24038fb8/docs/gate-counts.tsv) includes #93's 175 Host B tests. |
| [#96 BOTOPIA: reproducible AAOS baseline on dart-aaos-m2](https://github.com/dart-technologies/aaos-car-libs/pull/96) | `a9c704cc9d974759d5e0ea640993c53e349933f3` / 2026-12-11 18:27:41 | PR [CI: success](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48846431184), [Dependabot: skipped](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48846431220); push [CI: success](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48847515252). | 13 JVM suites in both runs: [PR: 995 tests](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48846431184/job/150200116901), [push: 1,006 tests](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48847515252/job/150204043261), both agree with their checked-out ledger. The separate [Outpost baseline](https://github.com/dart-technologies/aaos-car-libs/blob/a9c704cc9d974759d5e0ea640993c53e349933f3/docs/BOTOPIA-AAOS-BASELINE.md) at `22a13c3e` recorded an offline build, Host B 173/173, model 299/299 and existing UXR rows 9 → 4 → 9, not the winter integration. |
| [#97 BOTOPIA: Host B &lt;-&gt; a2uid-linux integrated transaction verifier and record](https://github.com/dart-technologies/aaos-car-libs/pull/97) | `6f98d694e13675271bfcde28eb6072df0fb4a3e4` / 2026-12-11 18:56:36 | PR [CI: success](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48851430677), [Dependabot: skipped](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48851430714); push [CI: success](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48852825208). | [PR](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48851430677/job/150217693352) and [push](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48852825208/job/150222573999) JVM gates: 13 suites, 1,006 tests, all agree. Separate [Outpost integration record](https://github.com/dart-technologies/aaos-car-libs/blob/6f98d694e13675271bfcde28eb6072df0fb4a3e4/docs/BOTOPIA-INTEGRATED-TRANSACTION.md): nine live AAOS-emulator checks, 248 daemon transactions, and 30/30 macOS arm64 CTest, using AAOS `a9c704cc` and QNX `15b5f48`. |

### AAOS branch-head CI

The [manual CI run on `botopia`](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48858953185) succeeded at [`6f98d694e13675271bfcde28eb6072df0fb4a3e4`](https://github.com/dart-technologies/aaos-car-libs/commit/6f98d694e13675271bfcde28eb6072df0fb4a3e4), which contains #93 and #94. The [executed-count gate](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48858953185/job/150244316394) reported 13 suites and 1,006 tests, including 186 Host B and 299 `a2ui-model` tests, both with zero failures, errors, or skips. This verifies the combined branch, not #93's original merge commit or #94's canceled push run.

### Why #96 reports two JVM totals

The [PR job](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48846431184/job/150200116901) checked out a test merge of the PR head into `157a0a81c` (#95), before #94. Its [ledger](https://github.com/dart-technologies/aaos-car-libs/blob/157a0a81cc378d313bf2c667d0c7a84a24038fb8/docs/gate-counts.tsv) recorded 175 Host B tests. The [push job](https://github.com/dart-technologies/aaos-car-libs/actions/runs/48847515252/job/150204043261) checked out `a9c704cc9` (#96), whose parent is `c718b5c2a` (#94). #94 added Host B policy-client and render-gate coverage and raised the [Host B ledger count](https://github.com/dart-technologies/aaos-car-libs/blob/c718b5c2a8f84d6de494d76f56a9660acfa9f56f/docs/gate-counts.tsv) to 186; the other 12 suite counts did not change. That accounts for all 11 additional tests (995 → 1,006). #96 itself changed only the baseline runner and its documentation.

## a2ui-qnx

Each linked PR **CI** run passed seven jobs: host build/CTest, ASan and UBSan, TSan, Ruff/shellcheck/clang-tidy, Qt interop, parser fuzz smoke, and vectors/conformance/mutation gates. No Actions push run was recorded on these `botopia` merge commits; the push trigger targets `main` only.

| Merged PR | Merge commit / time (UTC) | Actions run and conclusion | Recorded test results |
| --- | --- | --- | --- |
| [#4 Regression-test state-bound admission over loopback TCP](https://github.com/dart-technologies/a2ui-qnx/pull/4) | `f091779eafe8ce72602a2eef37ea3f0f13f420b3` / 2026-12-11 17:58:57 | PR [CI: success](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48840816641) | [Host CTest: 29/29](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48840816641/job/150179961289). PR also reports 28 passing Python interop checks. |
| [#5 BOTOPIA: operator-side safety-signal simulator + park/drive/repark timeline test](https://github.com/dart-technologies/a2ui-qnx/pull/5) | `a4cdc583c3339d1bb3e19406898dc7084a69daaa` / 2026-12-11 18:05:52 | PR [CI: success](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48842295568) | [Host CTest: 30/30](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48842295568/job/150185275207). PR reports three consecutive local passes of the timeline test. |
| [#6 Harden bound-mode admission: tag verification, state revision, token lifetime](https://github.com/dart-technologies/a2ui-qnx/pull/6) | `15b5f4888df482b38dbac35e105e78aeb558477b` / 2026-12-11 18:07:52 | PR [CI: success](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48842384849) | [Host CTest: 29/29](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48842384849/job/150185597975). PR reports 59 passing Python interop checks and 31 mutations with exact-once anchors. |
| [#8 BOTOPIA: add reproducible QNX Outpost baseline script](https://github.com/dart-technologies/a2ui-qnx/pull/8) | `c855e8c59e6c0a3858637d5faeb255923ea4a64e` / 2026-12-11 18:59:19 | PR [CI: success](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48851026562) | [Host CTest: 30/30](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48851026562/job/150216172446). Separate PR-reported Linode baseline: portable CTest 31/31, QNX SDP 8.0 cross-build and IFS image passed (27 test binaries), QEMU integration passed (13 suites plus `test_endpoint`). |
| [#9 docs: BOTOPIA implementation delta and 3-minute winter commute demo script](https://github.com/dart-technologies/a2ui-qnx/pull/9) | `95599362ccccc4da6df4f4188558ac498722918a` / 2026-12-11 19:07:26 | PR [CI: success](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48853471984) | [Host CTest: 30/30](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48853471984/job/150224878826); docs-only PR, no separate demo rehearsal reported. |
| [#10 BOTOPIA: add QNX-native vs Linux framed equivalence check and record](https://github.com/dart-technologies/a2ui-qnx/pull/10) | `72842bd1d719941cab672686cf114f83bdbde3b7` / 2026-12-11 19:11:14 | PR [CI: success](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48854182156) | [Host CTest: 30/30](https://github.com/dart-technologies/a2ui-qnx/actions/runs/48854182156/job/150227370158). Separate Linode [equivalence record](https://github.com/dart-technologies/a2ui-qnx/blob/72842bd1d719941cab672686cf114f83bdbde3b7/docs/botopia-qnx-equiv-record.json): 37 cases × 3 paths passed. PR also reports Linode portable CTest 31/31 and QNX SDP 8.0 `image-botopia` build exit 0. |

The Linux CI and Linode counts above are recorded independently. The Linode PR reports do not enumerate the CTest cases, so the difference is not attributed to a specific test here.

## External artifacts

- [Demo recording (`winter-commute.mp4`)](https://app.devin.ai/attachments/cc4f1537-1ffc-49a2-a9ec-5ee18f77c851/winter-commute.mp4) (3:10, offline AAOS emulator; Devin sign-in required). Park, drive, repark, and stale-signal behavior were captured live on Host B. Tamper, replay, and unauthorized cases are from portable tests and are labeled as such in the recording.
- [Verdict log (`verdicts.jsonl`)](https://app.devin.ai/attachments/2d57fb46-c342-4faa-b758-14141226e6b0/verdicts.jsonl) (Devin attachment). The local copy has 1,042 lines; SHA-256: `04aabe8773f7a3f40703fc4f8a350edf83a67a0068ad9cfe74d814425464747e`.

## Reproduce

Run each command from the corresponding repository root at the [candidate product snapshot](BOTOPIA-RELEASE-NOTES.md). Use a fresh output directory for each Outpost run.

**a2ui-qnx — portable Linux** (CMake, C++17 toolchain, Python 3 with PyYAML):

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

Run for this package at `72842bd1` on Linux x86_64 (GCC 11.4, CMake 4.5.1): **30/30 passed**.

**a2ui-qnx — QNX Outpost baseline** (QNX SDP 8.0 environment at `/root/qnx800/qnxsdp-env.sh` or set `QNX_SDP_ENV`, plus QEMU x86_64 and the Linux prerequisites):

```bash
scripts/botopia-qnx-baseline.sh "$HOME/botopia-rc-qnx"
```

This builds from a snapshot of `HEAD`, runs Linux CTest, cross-builds the IFS image, and boots it for QEMU integration including `test_endpoint`. It writes logs and `baseline.txt` to the output directory. For #10's separate equivalence check, build the `image-botopia` target in [the QNX Makefile](../qnx/Makefile.qnx) and pass that IFS and the Linux daemon binary to [`botopia-qnx-equiv.py`](../scripts/botopia-qnx-equiv.py).

**aaos-car-libs — AAOS Outpost baseline** (JDK 21, Android SDK, the AAOS AVD and prewarmed Gradle/Robolectric caches; use a persistent shell for the emulator):

```zsh
scripts/botopia-aaos-baseline.sh "$HOME/botopia-rc-aaos" --device
```

This runs the offline build and the two JVM suites, installs Host B, and captures the existing UXR park/drive/park sequence. It is not the Winter Commute live transaction; follow the [integrated transaction runbook](https://github.com/dart-technologies/aaos-car-libs/blob/6f98d694e13675271bfcde28eb6072df0fb4a3e4/docs/BOTOPIA-INTEGRATED-TRANSACTION.md) for that check. The QNX and AAOS Outpost commands were not rerun for this docs package.
