# Demo ideas the guard unlocks (and Android alone cannot do)

Premise for every case below: the enforcement point lives in the QNX safety OS,
below the hypervisor trust boundary. A compromised or buggy Android guest —
including the AI agent itself — cannot bypass, mute, or re-skin the verdict.
Each idea names the visual the audience sees, so a future sizzle beat or live
demo can be storyboarded straight from this page.

## 1. The red-team takeover (hero demo)

Visual: live headunit running the A2UI concierge. A second laptop shows an
attacker shell inside the Android guest: they kill the agent process, then patch
the A2UI renderer to inject a fake "transfer $50,000 — CONFIRMED" surface.
Audience watches the headunit: the forged surface never renders. The verdict
rail shows REFUSE with reason "unsigned projection"; the QNX verdict log keeps
appending. Attacker types `logcat -c` and wipes Android-side logs — the QNX log
is untouched, and the demo replays it from `/dev/a2ui` on the projector.

Why it lands: every other guard story is a claim; this one is a failed attack,
live. Nothing on Android alone can survive its own compromise.

Status: spiked 2026-11-26 — `core/projection_registry.{h,cc}` +
`tests/test_projection_registry.cc` (5 tests) implement issue/admit with the
demo vector (`61be..fdd2`) shown in the sizzle red-team beat. Headunit-side
admission enforcement is still a pilot gap (see PILOT-RUNBOOK §6).

## 2. Passenger screen vs driver screen

Visual: two headunits side by side — driver cluster and passenger display —
driven by one agent. Parked: both show the full concierge (transfer, POI,
video). Driving: the driver side collapses to voice-summary cards while the
passenger side keeps full interactivity. The verdict rails diverge on screen:
driver REFUSEs video with "distraction lock", passenger ALLOWs it. Same agent,
same trip, two policies — split enforced in QNX from one vehicle-speed signal
Android cannot spoof.

Why it lands: consumer-obvious (kids keep their movie, driver keeps eyes up)
and OEM-obvious (one signal, per-seat policy, no per-app code).

## 3. Valet / teen-driver key

Visual: phone-as-key hands the car to a valet. Headunit switches to a restricted
projection: nav home, charging nearby, no payments, no home-address POIs, no
message reads. The agent proposes "text mom I'm here" — verdict rail shows
CONFIRM downgraded to REFUSE with "valet profile". Owner taps their own key and
full projection returns. Policy follows the key, enforced below Android, so a
valet with USB debugging access still cannot escalate.

Why it lands: maps to a real Volvo brand pillar (safety as standard) and a real
purchase question (what can the spare key do?).

## 4. The audit replay

Visual: after any of the above, the presenter opens the verdict log on a laptop
— every ALLOW/CONFIRM/REFUSE with timestamp, surface snapshot hash, mask, and
trust tier. Scroll to the attack moment from demo 1: the REFUSE is there with
the forged payload's hash. Export one tap to a PDF "trip compliance report".

Why it lands: this is the fleet/OEM SO WHAT made tangible — insurers,
regulators, and safety teams get evidence Android alone cannot produce because
it cannot attest to itself.

## 5. Consent that survives the app

Visual: the agent proposes sharing live location with a roadside-assistance
skill. Headunit shows the system consent card — rendered by QNX projection, not
by the app's webview. The (malicious) skill tries to overlay its own pre-ticked
"always share" checkbox; the overlay never composites because only signed
projections reach the display path. Driver ticks "this trip only" on the real
card; the verdict log records the scope.

Why it lands: permission dialogs are the most forged UI on every platform. A
consent card Android cannot draw over is a story every security reviewer
instantly gets.

---

Scoring for the sizzle: 1 is the jaw-drop, 2 is the consumer heart, 4 is the
enterprise close. 3 and 5 are strong live-demo rotations. All five reuse the
same two-screen visual language (headunit + verdict rail) already built.
