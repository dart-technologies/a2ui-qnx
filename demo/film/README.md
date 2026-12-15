# Submission film production

Final-cut renderers for the submission video:
<https://youtu.be/pUEYxtromyw> (2:04, captions attached on YouTube).

- `render-sizzle-v16.py` — editorial timeline and content: AAOS emulator
  footage beside recorded QNX verdicts, serial-log excerpts, watchdog chart
- `render-sizzle-v17.py` — the final visual treatment (focus dissolves) over
  the v16 timeline; audio is inherited from v16 unchanged
- `sizzle_common.py` — shared encode/frame helpers
- `captions-v16.srt` — the published caption track (42 cues)
- `youtube-v16.txt` — the published video description with chapter links

## Inputs not shipped

The pipeline composites local production assets that are not part of this
repository: the AAOS emulator capture footage, the master audio/video
timeline, and rendered intermediates. The evidence the film cites *is* in
this repository: `demo/transcript.txt` (QNX serial log), `qnx/jitter_probe.cc`
(watchdog probe), and the codelab. Earlier iteration cuts (v3–v15) are
intentionally unpublished — this is the final chain only.

Render environment: python3 with Pillow and qrcode, plus ffmpeg.
