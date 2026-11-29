# Demo video script: "The concierge that degrades" (175 s)

Target: a public YouTube video under 3:00 showing a2ui-qnx functioning on its
target (QEMU x86_64, QNX 8.0). Narration is TTS rendered from this script; no
music, no third-party marks. The console transcript below is the CLI contract
for week 2: implement `a2uid`/`a2ui-drive` until the tape matches.

Spine scenario: `nyc_qnx_concierge` (`demo/nyc-qnx-concierge.json`): a
Hudson Yards to Queens Center pickup run — route preview, pickup card, Dart's
own Disco video queued en route; charging, Taiwanese dinner, and top-rated
coffee on arrival. Every venue is real and verified (see the vector's
parameterRationale). The video plays the policy story (parked → driving →
untrusted → second seam); the vector carries the full trip including arrival.

## Beats

### 0:00–0:12 — Title (card, no console)

`a2ui-qnx — a QNX-native A2UI policy service. Port of Dart aaos-car-libs policy
to QNX 8.0. Upstream: github.com/dart-technologies/aaos-car-libs`

Narration: "AI is coming to the dashboard. This is the service that decides
what it may show, and what it may do — running on QNX."

### 0:12–0:30 — Problem (architecture card)

Card: agent surface + vehicle snapshot → `a2uid` → projection + verdicts.
Narration: "An agent proposes a surface. The car reports its state. The service
returns only what the state allows. Parked, you get the full surface. Driving,
you get glances — and dangerous actions don't get a dialog, they get a refusal."

### 0:30–1:15 — Parked (console, mask 0x0)

```
$ a2ui-drive --signal --display driver --mask 0 --source delivered
$ a2ui-drive --scenario nyc_qnx_concierge
surface: queens_run (Text, Image, Row, Button, Video, TextField)
mask=0x0 BASELINE trusted
projection: Text, Image, Row, Button, Video, TextField
  mute     -> ALLOW    (SAFE)
  purchase -> CONFIRM  (CONSEQUENTIAL, parked: ask the driver)
  search   -> ALLOW    (TEXT_ENTRY)
```

Narration: "Parked at Hudson Yards, bound for Queens Center.
No restrictions, so the surface projects whole — route, pickup card,
search, and Dart's own video queued. Ordering asks first: consequential
actions always confirm when the car allows asking at all."

### 1:15–2:00 — Driving (console, mask 0x1ff)

```
$ a2ui-drive --signal --display driver --mask 1ff --source delivered
$ a2ui-drive --scenario nyc_qnx_concierge
mask=0x1ff FULLY_RESTRICTED trusted
projection: Text, Row, Button
  pruned: Image Video TextField
  mute     -> ALLOW    (SAFE: the video yields to audio, which is not visual)
  purchase -> REFUSE  (no confirmation at speed: a dialog doubles the glances)
```

Narration: "Rolling now — fully restricted. The image, the video, and the
search field are gone; three glanceable components survive. But the video's
audio continues, because muting it is not what the restriction asks for. And
notice what's missing: search has no line at all. A pruned component carries
no verdict — while buying is refused outright, because a confirmation dialog
at speed is a second glance."

### 2:00–2:20 — Untrusted reading (console, trust no)

```
$ a2ui-drive --signal --display driver --mask 0 --source disconnected
$ a2ui-drive --scenario nyc_qnx_concierge
mask=0x1ff UNTRUSTED (fail-closed)
projection: Text, Row, Button
  pruned: Image Video TextField
  mute     -> ALLOW    (SAFE: the video yields to audio, which is not visual)
  purchase -> REFUSE  (fail-closed: untrusted reading)
```

Narration: "And when the reading can't be trusted — a stale snapshot is
byte-identical to 'no restrictions' — the service fails closed. Same
projection as driving, same verdicts, different reason."

### 2:20–2:40 — Second seam (console, resmgr)

```
$ a2ui-drive --signal --display driver --mask 1ff --source delivered
$ a2ui-drive --scenario nyc_qnx_concierge --via /dev/a2ui
mask=0x1ff FULLY_RESTRICTED trusted
projection: Text, Row, Button
  pruned: Image Video TextField
  mute     -> ALLOW    (SAFE: the video yields to audio, which is not visual)
  purchase -> REFUSE  (no confirmation at speed: a dialog doubles the glances)
```

Narration: "Same policy, second seam: the verdicts through the resource
manager are identical to the channel's. One engine, two QNX-native doors."

### 2:40–2:55 — Evidence card

Card: repo URL, build line (`qcc`, QNX 8.0, QEMU x86_64), and the map below.
Narration: "Portable policy, native IPC, versioned tests. Built for the QNX
Global Hackathon — links below."

## Footage checklist

- [ ] QEMU serial console, full run, one continuous take (target transcript above)
- [ ] `pidin` frame showing `a2uid` beside the drive client (microkernel story)
- [ ] Title / architecture / evidence cards (repo-rendered PNGs, no external assets)
- [ ] Duration check: `ffprobe` total < 180 s; judges stop at 3:00 regardless

## Recording (week 2, on the Linux host)

```
qemu-system-x86_64 -m 2048 -nographic -serial file:demo/console.log \
  -drive file=images/ifs-a2ui.bin,format=raw,if=ide
# drive the target transcript over the serial console; screen-record the terminal
ffmpeg -i console-cast.mp4 -i cards/%02d.png -filter_complex concat \
  -c:v libx264 -movflags +faststart a2ui-qnx-demo.mp4
```

## Evidence map (for the submission text)

| What the judges check | Where it is |
|---|---|
| Builds for QNX 8.0 | `qnx/` sources, mkifs buildfile in `images/`, build instructions in README |
| Runs on QNX (QEMU x86_64) | Video 0:30–2:40; `a2uid` + `a2ui-drive` sources |
| Native message passing | `qnx/channel_server.cc`: `name_attach` + `MsgReceive` / `MsgReply` (video 0:30–2:20) |
| Resource manager | `qnx/resmgr_frontend.cc`: `resmgr_attach` as `/dev/a2ui` (video 2:20–2:40) |
| Portable policy | `core/`: restriction bitmask, GLANCEABLE set, ALLOW/CONFIRM/REFUSE |
| Tests replay upstream vectors | `tests/`: conformance YAML + corpus cases, host and QEMU |
| Upstream reference | UPSTREAM.md pin + URL (never a fork) |
