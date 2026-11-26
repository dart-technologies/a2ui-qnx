#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Sizzle v2: split-screen headunit + QNX rail, flow overlay, enterprise beat.

See demo/SIZZLE-SCRIPT.md. Reuses render-video.py helpers (cards, console,
TTS) and the v1 narration audio; fetches only the four sizzle-only lines.
Headunit source: demo/footage/poi-parked-drive.mp4 (real emulator capture).

Usage: set -a; source /path/to/aaos-car-libs/.env; set +a
       python3 demo/render-sizzle.py
"""
import glob
import importlib.util
import os
import shutil
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
WIDTH, HEIGHT, FPS = 1920, 1080, 30
LEFT_W = 1152  # headunit panel
DIVIDER = 4
RAIL_W = WIDTH - LEFT_W - DIVIDER

_spec = importlib.util.spec_from_file_location(
    "render_video", os.path.join(HERE, "render-video.py"))
render_video = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(render_video)

BG = (24, 28, 30)
FG = (255, 255, 255)
DIM = (143, 143, 139)
CORAL = (255, 68, 58)
GAIN = (6, 202, 95)
LOSS = (228, 32, 60)
ORANGE = (255, 190, 91)

STATE_COLORS = {"PARKED": (6, 202, 95), "DRIVING": (255, 190, 91),
                "UNTRUSTED": (228, 32, 60), "PROOF": (192, 192, 187)}


def sizzle_audio(seg_id, text_by_id):
    out_dir = os.path.join(HERE, "sizzle-audio")
    os.makedirs(out_dir, exist_ok=True)
    out_path = os.path.join(out_dir, seg_id + ".mp3")
    if os.path.exists(out_path):
        print(f"sizzle-audio/{seg_id}.mp3 cached (no spend)")
        return out_path
    # Temporarily reuse the v1 fetcher with our output dir via symlink farm:
    # simplest is to call it and move the file.
    path = render_video.tts_fetch("sizzle-" + seg_id, text_by_id[seg_id])
    os.rename(path, out_path)
    return out_path


def read_sizzle_narration():
    items = {}
    with open(os.path.join(HERE, "sizzle-narration.txt"), encoding="utf-8") as handle:
        for line in handle:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            seg_id, _, text = line.partition("|")
            items[seg_id.strip()] = text.strip()
    return items


def rail_frame(lines, state_label):
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (RAIL_W, HEIGHT), BG)
    draw = ImageDraw.Draw(image)
    bar_color = STATE_COLORS.get(state_label, (60, 60, 60))
    font = render_video.load_font(26, 600)
    small = render_video.load_font(20, 500)
    draw.text((20, 14), state_label, font=font, fill=bar_color)
    draw.text((20, 76), "QNX LAYER — LIVE VERDICTS", font=small, fill=DIM)
    small = render_video.load_mono(18)
    line_height = 28
    max_lines = (HEIGHT - 130) // line_height
    wrapped = []
    for line in lines[-max_lines:]:
        while len(line) > 56:
            cut = line.rfind(" ", 0, 56)
            if cut <= 0:
                cut = 56
            wrapped.append(line[:cut])
            line = "  " + line[cut:].lstrip()
        wrapped.append(line)
    lines = wrapped
    y = 120
    for line in lines[-max_lines:]:
        color = FG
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
        draw.text((20, y), line[:62], font=small, fill=color)
        y += line_height
    return image


def headunit_frames(src, start, end, count, tmpdir):
    """Extract `count` evenly spaced frames from src[start:end] as PIL images."""
    from PIL import Image
    pattern = os.path.join(tmpdir, "hu-%04d.png")
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-ss", str(start), "-i", src,
                    "-t", str(end - start), "-vf", f"fps={count / (end - start):.3f}",
                    pattern], check=True)
    frames = []
    for index in range(1, count + 1):
        path = os.path.join(tmpdir, f"hu-{index:04d}.png")
        if os.path.exists(path):
            frames.append(Image.open(path).convert("RGB"))
    while len(frames) < count:
        frames.append(frames[-1] if frames else Image.new("RGB", (1080, 600), (0, 0, 0)))
    return frames[:count]


def split_frame(headunit, rail_lines, state_label, banner=None, progress=1.0):
    from PIL import Image, ImageDraw
    canvas = Image.new("RGB", (WIDTH, HEIGHT), BG)
    fitted = headunit.resize((LEFT_W, 648))
    canvas.paste(fitted, (0, (HEIGHT - 648) // 2))
    draw = ImageDraw.Draw(canvas)
    font = render_video.load_font(22, 500)
    draw.text((24, 18), "HEADUNIT — AAOS", font=font, fill=DIM)
    draw.rectangle([LEFT_W, 0, LEFT_W + DIVIDER, HEIGHT], fill=(44, 48, 50))
    canvas.paste(rail_frame(rail_lines, state_label), (LEFT_W + DIVIDER, 0))
    if banner is not None:
        text, color, show_from = banner
        if progress >= show_from:
            stamp_font = render_video.load_font(28, 600)
            width = draw.textlength(text, font=stamp_font)
            x0 = (LEFT_W - width) / 2 - 20
            draw.rounded_rectangle([x0, 788, x0 + width + 40, 838], radius=4,
                                   fill=(24, 28, 30), outline=color, width=2)
            draw.text((x0 + 20, 794), text, font=stamp_font, fill=color)
    return canvas


def flow_frame(progress):
    """Enterprise overlay: agent -> a2uid -> headunit with verdict stamps."""
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(image)
    title_font = render_video.load_font(40, 600)
    body_font = render_video.load_font(26, 500)
    small_font = render_video.load_font(22, 400)
    boxes = [("AGENT SURFACE", 260, DIM), ("a2uid  •  QNX", 810, CORAL),
             ("HEADUNIT", 1360, FG)]
    box_w, box_h, box_y = 300, 150, 285
    for label, x, color in boxes:
        draw.rounded_rectangle([x, box_y, x + box_w, box_y + box_h], radius=4,
                               outline=color, width=3)
        width = draw.textlength(label, font=body_font)
        draw.text((x + (box_w - width) / 2, box_y + 58), label, font=body_font, fill=color)
    draw.text((260, 480), "untrusted Android guest", font=small_font, fill=DIM)
    draw.text((810, 480), "safety OS enforcement", font=small_font, fill=DIM)
    draw.text((1360, 480), "governed pixels", font=small_font, fill=DIM)
    # Packets travel both hops; verdict stamps pop after 40%.
    for hop in range(2):
        x0 = 560 + hop * 550
        x1 = x0 + 250
        y = box_y + box_h // 2
        draw.line([x0, y, x1, y], fill=(60, 60, 60), width=4)
        for dot in range(3):
            phase = (progress * 2 + dot / 3.0 + hop * 0.5) % 1.0
            draw.ellipse([x0 + phase * (x1 - x0) - 9, y - 9, x0 + phase * (x1 - x0) + 9, y + 9],
                         fill=ORANGE if hop == 0 else GAIN)
    if progress > 0.4:
        for index, (verdict, color) in enumerate(
                [("ALLOW", GAIN), ("CONFIRM", ORANGE), ("REFUSE", LOSS)]):
            draw.rounded_rectangle([715 + index * 170, 540, 865 + index * 170, 590], radius=4,
                                   outline=color, width=2)
            width = draw.textlength(verdict, font=small_font)
            draw.text((715 + index * 170 + (150 - width) / 2, 552), verdict, font=small_font,
                      fill=color)
    head = "Every verdict comes from QNX — beside Android, never inside it."
    width = draw.textlength(head, font=title_font)
    draw.text(((WIDTH - width) / 2, 110), head, font=title_font, fill=FG)
    return image


def encode_frames(frames, audio_path, out_path, duration, tmpdir):
    # PNG sequence, never a stdin pipe: a mid-encode pipe break truncates the
    # video silently. The frame count is asserted before ffmpeg runs.
    expected = max(1, int(round(duration * FPS)))
    if len(frames) != expected:
        raise SystemExit(f"{out_path}: built {len(frames)} frames, want {expected}")
    seqdir = tempfile.mkdtemp(prefix="seg-", dir=tmpdir)
    for index, frame in enumerate(frames):
        frame.convert("RGB").save(os.path.join(seqdir, f"f-{index:05d}.png"))
    subprocess.run(
        ["ffmpeg", "-y", "-v", "error", "-framerate", str(FPS),
         "-i", os.path.join(seqdir, "f-%05d.png"), "-i", audio_path,
         "-c:v", "libx264", "-pix_fmt", "yuv420p",
         "-c:a", "aac", "-b:a", "128k", "-af", "apad", "-t", f"{duration:.2f}",
         out_path],
        check=True)
    shutil.rmtree(seqdir, ignore_errors=True)


def scale1080(image):
    return image.resize((WIDTH, HEIGHT), resample=2)  # BILINEAR; cards upscale cleanly


def check_segment(part):
    def probe(stream):
        out = subprocess.run(["ffprobe", "-v", "error", "-select_streams", stream,
                              "-show_entries", "stream=duration,nb_frames", "-of", "csv=p=0",
                              part], capture_output=True, text=True, check=True)
        return out.stdout.strip().split(",")

    video_dur, frames = probe("v:0")
    audio_dur = probe("a:0")[0]
    print(f"{os.path.basename(part)}: video={video_dur}s/{frames}f audio={audio_dur}s")
    if abs(float(video_dur) - float(audio_dur)) > 0.6:
        raise SystemExit(f"A/V MISMATCH in {part}: video {video_dur}s vs audio {audio_dur}s")


def main():
    for stale in glob.glob(os.path.join(HERE, "siz-*.mp4")):
        os.remove(stale)
    tmpdir = tempfile.mkdtemp(prefix="sizzle-")
    narration = read_sizzle_narration()
    total_new = sum(len(text) for text in narration.values())
    print(f"new narration: {total_new} chars")
    audio = {}
    for seg_id, text in narration.items():
        audio[seg_id] = sizzle_audio(seg_id, narration)
    for seg_id in ("title", "problem", "resmgr", "evidence"):
        audio[seg_id] = os.path.join(HERE, "audio", seg_id + ".mp3")
        if not os.path.exists(audio[seg_id]):
            raise SystemExit(f"missing v1 audio {seg_id}; run render-video.py first")
    durations = {seg_id: render_video.probe_duration(path) for seg_id, path in audio.items()}
    for seg_id, duration in durations.items():
        print(f"audio {seg_id}: {duration:.1f}s")

    footage = os.path.join(HERE, "footage", "poi-parked-drive.mp4")
    chunks = render_video.split_beats(render_video.read_transcript())
    # chunks: [prologue, parked, driving, untrusted, resmgr(+prompt)]
    beats = {"parked": (chunks[0] + chunks[1], "PARKED", 8.0, 12.5),
             "driving": (chunks[2], "DRIVING", 12.5, 20.0),
             "untrusted": (chunks[3], "UNTRUSTED", 12.5, 20.0)}
    resmgr_lines = [line for line in chunks[4] if line.strip() != "#"]

    parts = []
    for seg_id in ("title", "problem"):
        title_lines, body_lines = render_video.CARDS[seg_id]
        duration = durations[seg_id] + 0.8
        frames = render_video.hold_frames(
            render_video.card_frame(title_lines, body_lines), duration)
        out = os.path.join(HERE, f"siz-{seg_id}.mp4")
        encode_frames([scale1080(frame) for frame in frames], audio[seg_id], out, duration, tmpdir)
        parts.append(out)

    shown = []
    for beat, voice in (("parked", "parked2"), ("driving", "driving2"),
                        ("untrusted", "untrusted2")):
        lines, state, start, end = beats[beat]
        duration = max(durations[voice] + 0.8, len(lines) * 0.4)
        count = max(1, int(round(duration * FPS)))
        hu = headunit_frames(footage, start, end, max(1, count // 5), tmpdir)
        frames = []
        for index in range(count):
            shown_count = min(len(lines), 1 + index * len(lines) // count)
            frames.append(split_frame(hu[(index // 5) % len(hu)], shown + lines[:shown_count],
                                      state))
        shown = shown + lines
        out = os.path.join(HERE, f"siz-{beat}.mp4")
        encode_frames(frames, audio[voice], out, duration, tmpdir)
        parts.append(out)

    # Resmgr proof: full-width console + IDENTICAL stamp on the last third.
    duration = max(durations["resmgr"] + 0.8, len(resmgr_lines) * 0.4)
    count = max(1, int(round(duration * FPS)))
    frames = []
    for index in range(count):
        shown_count = min(len(resmgr_lines), 1 + index * len(resmgr_lines) // count)
        frame = render_video.console_frame(resmgr_lines[:shown_count])
        if index > count * 2 // 3:
            from PIL import ImageDraw
            draw = ImageDraw.Draw(frame)
            font = render_video.load_font(34, 600)
            stamp = "IDENTICAL VERDICTS — CHANNEL ≡ RESMGR"
            width = draw.textlength(stamp, font=font)
            draw.rounded_rectangle([640 - width / 2 - 24, 640, 640 + width / 2 + 24, 694],
                                   radius=4, outline=(6, 202, 95), width=3)
            draw.text((640 - width / 2, 648), stamp, font=font, fill=(6, 202, 95))
        frames.append(scale1080(frame))
    out = os.path.join(HERE, "siz-resmgr.mp4")
    encode_frames(frames, audio["resmgr"], out, duration, tmpdir)
    parts.append(out)

    # Enterprise flow overlay.
    duration = durations["enterprise"] + 0.8
    count = max(1, int(round(duration * FPS)))
    frames = [flow_frame(index / max(1, count - 1)) for index in range(count)]
    out = os.path.join(HERE, "siz-enterprise.mp4")
    encode_frames(frames, audio["enterprise"], out, duration, tmpdir)
    parts.append(out)

    title_lines, body_lines = render_video.CARDS["evidence"]
    duration = durations["evidence"] + 0.8
    frames = render_video.hold_frames(
        render_video.card_frame(title_lines, body_lines), duration)
    out = os.path.join(HERE, "siz-evidence.mp4")
    encode_frames(frames, audio["evidence"], out, duration, tmpdir)
    parts.append(out)

    for part in parts:
        check_segment(part)
    concat_path = os.path.join(HERE, "siz-concat.txt")
    with open(concat_path, "w", encoding="utf-8") as handle:
        for part in parts:
            handle.write(f"file '{part}'\n")
    final = os.path.join(HERE, "a2ui-qnx-sizzle.mp4")
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "concat", "-safe", "0",
                    "-i", concat_path, "-c", "copy", final], check=True)
    total = render_video.probe_duration(final)
    print(f"final: {final} ({total:.1f}s)")
    if total >= 180:
        raise SystemExit("OVER 3:00 - trim narration or pacing")
    for part in parts:
        os.remove(part)
    os.remove(concat_path)
    shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == "__main__":
    main()
