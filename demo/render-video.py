#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Builds the <3-minute demo video from the real QEMU transcript + TTS.

Segments: title card, arch card, 4 console beats (real transcript lines),
evidence card. Console footage replays demo/transcript.txt verbatim; only the
kernel preamble is skipped (footage starts at "starting a2uid").

Writes demo/audio/*.mp3 (skipped when present: no re-spend), demo/*.mp4.
Needs ELEVENLABS_API_KEY in env, ffmpeg/ffprobe, Pillow. Usage:
  set -a; source /path/to/aaos-car-libs/.env; set +a
  python3 demo/render-video.py
"""
import json
import os
import subprocess
import sys
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
WIDTH, HEIGHT, FPS = 1280, 720, 30
TTS_MODEL = "eleven_multilingual_v2"
TTS_FORMAT = "mp3_44100_128"
TTS_VOICE = "EXAVITQu4vr4xnSDxMaL"  # navigator persona (Sarah), repo standard
TTS_SETTINGS = {"stability": 0.66, "similarity_boost": 0.72, "style": 0.05,
                "use_speaker_boost": True, "speed": 0.96}


def read_narration():
    segments = []
    with open(os.path.join(HERE, "narration.txt"), encoding="utf-8") as handle:
        for line in handle:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            seg_id, _, text = line.partition("|")
            segments.append((seg_id.strip(), text.strip()))
    return segments


def read_transcript():
    """Transcript lines minus the leading # header block (the trailing '# '
    shell prompt is content and is kept)."""
    lines = []
    with open(os.path.join(HERE, "transcript.txt"), encoding="utf-8") as handle:
        raw = [line.rstrip("\n") for line in handle]
    start = 0
    while start < len(raw) and raw[start].startswith("#"):
        start += 1
    started = False
    for line in raw[start:]:
        if line == "starting a2uid":
            started = True
        if started:
            lines.append(line)
    return lines


def split_beats(lines):
    """Split footage lines at 'demo: ' markers -> [(beat_id, [lines])]."""
    beats, current = [], []
    for line in lines:
        if line.startswith("demo: ") and current:
            beats.append(current)
            current = []
        current.append(line)
    if current:
        beats.append(current)
    # First chunk is prologue (a2uid startup); beats follow in script order.
    return beats


def tts_fetch(seg_id, text):
    out_dir = os.path.join(HERE, "audio")
    os.makedirs(out_dir, exist_ok=True)
    out_path = os.path.join(out_dir, seg_id + ".mp3")
    if os.path.exists(out_path):
        print(f"audio/{seg_id}.mp3 cached ({len(text)} chars, no spend)")
        return out_path
    key = os.environ.get("ELEVENLABS_API_KEY", "")
    if not key:
        raise SystemExit("ELEVENLABS_API_KEY is not set")
    body = json.dumps({"text": text, "model_id": TTS_MODEL,
                       "voice_settings": TTS_SETTINGS}).encode()
    request = urllib.request.Request(
        f"https://api.elevenlabs.io/v1/text-to-speech/{TTS_VOICE}"
        f"?output_format={TTS_FORMAT}", data=body,
        headers={"xi-api-key": key, "Content-Type": "application/json"})
    with urllib.request.urlopen(request) as response:
        data = response.read()
    with open(out_path, "wb") as handle:
        handle.write(data)
    print(f"audio/{seg_id}.mp3 fetched ({len(text)} chars)")
    return out_path


def probe_duration(path):
    out = subprocess.run(["ffprobe", "-v", "quiet", "-show_entries",
                          "format=duration", "-of", "csv=p=0", path],
                         capture_output=True, text=True, check=True)
    return float(out.stdout.strip())


ONEST = os.path.join(HERE, "fonts", "Onest.ttf")


def load_font(size, weight=400):
    """Onest for prose (brand typeface; Regular 400 / Medium 500 / SemiBold 600)."""
    from PIL import ImageFont
    font = ImageFont.truetype(ONEST, size)
    try:
        font.set_variation_by_axes([weight])
    except (OSError, ValueError):
        pass
    return font


def load_mono(size):
    """Monospace for console/rail artifacts (technical readouts, not prose)."""
    from PIL import ImageFont
    for candidate in ("/System/Library/Fonts/Supplemental/Menlo.ttc",
                      "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"):
        try:
            return ImageFont.truetype(candidate, size)
        except OSError:
            continue
    return ImageFont.load_default(size=size)


# QNX brand tokens (docs/DESIGN-PRINCIPLES.md): Coral marks the product and
# beat openers; verdicts use the presentations palette; prose is white on
# Dark, secondary copy Gray 2.
BG = (24, 28, 30)
FG = (255, 255, 255)
DIM = (143, 143, 139)
CORAL = (255, 68, 58)
GAIN = (6, 202, 95)
LOSS = (228, 32, 60)
ORANGE = (255, 190, 91)
GRAY1 = (192, 192, 187)
DIVIDER = (44, 48, 50)


def card_frame(title_lines, body_lines):
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(image)
    title_font, body_font = load_font(64, 600), load_font(30, 400)
    y = 170
    for line in title_lines:
        width = draw.textlength(line, font=title_font)
        draw.text(((WIDTH - width) / 2, y), line, font=title_font, fill=FG)
        y += 90
    y += 20
    for line in body_lines:
        width = draw.textlength(line, font=body_font)
        draw.text(((WIDTH - width) / 2, y), line, font=body_font, fill=DIM)
        y += 48
    return image


def console_frame(visible_lines):
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(image)
    font = load_mono(25)
    line_height = 34
    # Last N lines that fit.
    max_lines = (HEIGHT - 60) // line_height
    shown = visible_lines[-max_lines:]
    y = 30
    for line in shown:
        color = FG
        # Verdict hues only where a verdict was cast (vote lines, a2uid
        # verdicts) — never on prose that merely mentions the word, like an
        # attacker's forged "CONFIRMED".
        zone = " -> " in line or line.startswith("a2uid: ")
        if zone and "REFUSE" in line:
            color = LOSS
        elif zone and "CONFIRM" in line:
            color = ORANGE
        elif zone and "ALLOW" in line:
            color = GAIN
        elif line.startswith("demo: "):
            color = CORAL
        elif line.startswith("mask="):
            color = ORANGE
        draw.text((36, y), line[:100], font=font, fill=color)
        y += line_height
    return image


def encode_segment(frames, audio_path, out_path, duration):
    """Encode exactly len(frames) of video; pad audio with silence to match.

    Exact frame counts (never -shortest with an overlong video: ffmpeg exits
    early and the pipe breaks).
    """
    video = subprocess.Popen(
        ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
         "-s", f"{WIDTH}x{HEIGHT}", "-framerate", str(FPS), "-i", "-",
         "-i", audio_path, "-c:v", "libx264", "-pix_fmt", "yuv420p",
         "-c:a", "aac", "-b:a", "128k", "-af", "apad", "-t", f"{duration:.2f}",
         out_path],
        stdin=subprocess.PIPE)
    try:
        for frame in frames:
            video.stdin.write(frame.tobytes())
    except BrokenPipeError:
        pass
    try:
        video.stdin.close()
    except BrokenPipeError:
        pass
    if video.wait() != 0:
        raise SystemExit(f"ffmpeg failed for {out_path}")


def hold_frames(image, seconds):
    return [image] * max(1, int(round(seconds * FPS)))


def beat_frames(prior_lines, new_lines, seconds):
    """Append new_lines evenly across exactly `seconds`, prior static."""
    total_frames = max(1, int(round(seconds * FPS)))
    frames = []
    for index in range(total_frames):
        shown = min(len(new_lines), 1 + index * len(new_lines) // total_frames)
        frames.append(console_frame(prior_lines + new_lines[:shown]))
    return frames


CARDS = {
    "title": (["a2ui-qnx"],
              ["A QNX-native A2UI policy service",
               "Port of Dart aaos-car-libs policy to QNX 8.0",
               "github.com/dart-technologies/a2ui-qnx"]),
    "problem": (["An agent proposes.", "The car disposes."],
                ["surface + vehicle snapshot  ->  a2uid  ->  projection + verdicts",
                 "channel IPC  •  /dev/a2ui  •  fail-closed by construction"]),
    "evidence": (["Evidence"],
                 ["qnx/channel_server.cc — name_attach / MsgReceive / MsgReply",
                  "qnx/resmgr_frontend.cc — resmgr_attach as /dev/a2ui",
                  "core/ — bitmask policy, ALLOW / CONFIRM / REFUSE",
                  "tests/ — 107 cases green on Linux and QEMU",
                  "jitter: 100Hz x 1000, 19.6k flood txns, max 1.1ms, 0 missed",
                  "Built: qcc 12.2, QNX 8.0, QEMU x86_64 (TCG)"]),
}


def main():
    narration = dict(read_narration())
    for seg_id, text in narration.items():
        print(f"segment {seg_id}: {len(text)} chars")
    total_chars = sum(len(text) for _, text in narration.items())
    print(f"total narration: {total_chars} chars")

    audio = {}
    for seg_id, text in narration.items():
        audio[seg_id] = tts_fetch(seg_id, text)
    durations = {seg_id: probe_duration(path) for seg_id, path in audio.items()}
    for seg_id, duration in durations.items():
        print(f"audio {seg_id}: {duration:.1f}s")

    chunks = chunks_of_transcript()
    # chunks[0] is the prologue (a2uid startup); merge it into the parked beat.
    beats = {"parked": chunks[0] + chunks[1], "driving": chunks[2],
             "untrusted": chunks[3], "resmgr": chunks[4]}

    parts = []
    parts.append(card_segment("title", durations["title"]))
    parts.append(card_segment("problem", durations["problem"]))
    shown = []
    for beat in ("parked", "driving", "untrusted", "resmgr"):
        duration = max(durations[beat] + 0.8, len(beats[beat]) * 0.4)
        frames = beat_frames(shown, beats[beat], duration)
        shown = shown + beats[beat]
        out = os.path.join(HERE, f"seg-{beat}.mp4")
        encode_segment(frames, audio[beat], out, duration)
        parts.append(out)
    parts.append(card_segment("evidence", durations["evidence"]))

    concat_path = os.path.join(HERE, "concat.txt")
    with open(concat_path, "w", encoding="utf-8") as handle:
        for part in parts:
            handle.write(f"file '{part}'\n")
    final = os.path.join(HERE, "a2ui-qnx-demo.mp4")
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "concat", "-safe", "0",
                    "-i", concat_path, "-c", "copy", final], check=True)
    total = probe_duration(final)
    print(f"final: {final} ({total:.1f}s)")
    if total >= 180:
        raise SystemExit("OVER 3:00 - trim narration or pacing")
    for part in parts:
        os.remove(part)
    os.remove(concat_path)


def chunks_of_transcript():
    return split_beats(read_transcript())


def card_segment(seg_id, seconds):
    title_lines, body_lines = CARDS[seg_id]
    out = os.path.join(HERE, f"seg-{seg_id}.mp4")
    duration = seconds + 0.8
    encode_segment(hold_frames(card_frame(title_lines, body_lines), duration),
                   os.path.join(HERE, "audio", seg_id + ".mp3"), out, duration)
    return out


if __name__ == "__main__":
    main()

