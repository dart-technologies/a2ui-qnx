#!/usr/bin/env python3
# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Sizzle v3: problem/solution contrast, Host B splits, 2x2 grid, SO WHAT.

Supersedes render-sizzle.py v2 (kept reproducible). Reuses its split/rail/flow
renderers plus v1 cards and all previously fetched audio; fetches only the new
v3 lines. Headunit source is Host B (polished car-ui): the Queens Center run,
demo/footage/queens-hostb-raw.mp4.

Usage: set -a; source /path/to/aaos-car-libs/.env; set +a
       python3 demo/render-sizzle-v3.py
"""
import importlib.util
import os
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
WIDTH, HEIGHT, FPS = 1920, 1080, 30


def load_module(name, filename):
    spec = importlib.util.spec_from_file_location(
        name, os.path.join(HERE, filename))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


rv = load_module("render_video", "render-video.py")
v2 = load_module("render_sizzle", "render-sizzle.py")

BG = (24, 28, 30)
FG = (255, 255, 255)
DIM = (143, 143, 139)
CORAL = (255, 68, 58)
GAIN = (6, 202, 95)
LOSS = (228, 32, 60)
ORANGE = (255, 190, 91)


def problem_frame():
    """UNSOLVED vs SOLVED: the whole pitch in six rows, no paragraphs."""
    from PIL import Image, ImageDraw
    image = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(image)
    title_font, row_font = rv.load_font(44, 600), rv.load_font(30, 400)
    draw.line([WIDTH // 2, 120, WIDTH // 2, HEIGHT - 120], fill=(44, 48, 50), width=3)
    columns = [(90, "TODAY: UNGOVERNED", LOSS,
                ["AI proposes, car allows everything", "full video at speed",
                 "buy without asking", "no record of why"]),
               (1010, "WITH a2ui-qnx", GAIN,
                ["every surface decided", "glances at speed",
                 "consequential refused outright", "verdict log as evidence"])]
    for x, title, color, rows in columns:
        width = draw.textlength(title, font=title_font)
        draw.text((x + (830 - width) / 2, 150), title, font=title_font, fill=color)
        y = 280
        for row in rows:
            draw.text((x + 40, y), row, font=row_font, fill=FG)
            y += 80
    return image


def grid_rail(lines):
    """Compact rail still sized exactly for a grid quadrant (no distortion)."""
    from PIL import Image, ImageDraw
    qw, qh = WIDTH // 2, HEIGHT // 2
    image = Image.new("RGB", (qw - 24, qh - 70), BG)
    draw = ImageDraw.Draw(image)
    font = rv.load_mono(19)
    wrapped = []
    for line in lines[-14:]:
        while len(line) > 56:
            cut = line.rfind(" ", 0, 56)
            if cut <= 0:
                cut = 56
            wrapped.append(line[:cut])
            line = "  " + line[cut:].lstrip()
        wrapped.append(line)
    lines = wrapped
    y = 8
    for line in lines[-14:]:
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
        draw.text((8, y), line[:74], font=font, fill=color)
        y += 30
    return image


REPO_URL = "https://github.com/dart-technologies/a2ui-qnx"
FLOW_COLORS = [(255, 190, 91), (255, 190, 91), (6, 202, 95), (192, 192, 187)]
FLOW_PERIODS = [2.4, 1.6, 2.8, 3.2]


def arch_flow_paths():
    """Parse the flow polylines from docs/architecture.svg (single source)."""
    import re
    svg = open(os.path.join(HERE, "..", "docs", "architecture.svg")).read()
    paths = []
    for match in re.findall(r'<path id="flow\d" d="([^"]+)"', svg):
        points = []
        for token in match.replace("M", "").split("L"):
            x, y = token.split(",")
            points.append((float(x), float(y)))
        paths.append(points)
    assert len(paths) == 4, paths
    return paths


def arch_base_image(tmpdir):
    import cairosvg
    out = os.path.join(tmpdir, "arch-base.png")
    cairosvg.svg2png(url=os.path.join(HERE, "..", "docs", "architecture.svg"),
                     write_to=out, output_width=WIDTH, output_height=HEIGHT)
    from PIL import Image
    return Image.open(out).convert("RGB")


def arch_frame(base, paths, time_s):
    """Base diagram plus packets interpolated along each flow polyline."""
    from PIL import ImageDraw
    frame = base.copy()
    draw = ImageDraw.Draw(frame)
    for points, color, period in zip(paths, FLOW_COLORS, FLOW_PERIODS):
        lengths = [0.0]
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            lengths.append(lengths[-1] + abs(x1 - x0) + abs(y1 - y0))
        total = lengths[-1]
        dots = 2 if period in (2.4, 2.8) else 1
        for dot in range(dots):
            distance = ((time_s / period + dot / dots) % 1.0) * total
            index = 0
            while index < len(lengths) - 2 and lengths[index + 1] < distance:
                index += 1
            span = lengths[index + 1] - lengths[index] or 1.0
            frac = (distance - lengths[index]) / span
            x = points[index][0] + (points[index + 1][0] - points[index][0]) * frac
            y = points[index][1] + (points[index + 1][1] - points[index][1]) * frac
            radius = 10 if dots == 2 else 8
            draw.ellipse([x - radius, y - radius, x + radius, y + radius], fill=color)
    return frame


def qr_frame():
    import qrcode
    from PIL import Image, ImageDraw
    qr = qrcode.QRCode(box_size=12, border=2)
    qr.add_data(REPO_URL)
    code = qr.make_image().convert("RGB")
    frame = Image.new("RGB", (WIDTH, HEIGHT), BG)
    frame.paste(code, ((WIDTH - code.size[0]) // 2, 200))
    draw = ImageDraw.Draw(frame)
    title_font, body_font = rv.load_font(54, 600), rv.load_font(30, 400)
    title = "SCAN TO EXPLORE"
    width = draw.textlength(title, font=title_font)
    draw.text(((WIDTH - width) / 2, 90), title, font=title_font, fill=CORAL)
    width = draw.textlength(REPO_URL, font=body_font)
    draw.text(((WIDTH - width) / 2, 200 + code.size[1] + 30), REPO_URL,
              font=body_font, fill=DIM)
    return frame


def audit_frame():
    """Second half of evidence: three real JSONL audit lines from the tape."""
    from PIL import Image, ImageDraw
    import textwrap
    lines = [line for line in rv.read_transcript() if line.startswith('{"tMonoNs"')]
    # Story arc, not tail: parked CONFIRM beat, driving REFUSE beat, purchase REFUSE.
    parked = next((line for line in lines if '"mask":0' in line), None)
    driving = next((line for line in lines if '"mask":511' in line and '"decisions":{}' not in line
                    and '"op":"drive"' in line), None)
    invoke = next((line for line in lines if '"op":"invoke"' in line), None)
    picked = [line for line in (parked, driving, invoke) if line]
    shown = picked if len(picked) == 3 else (lines[-3:] if len(lines) >= 3 else lines)
    frame = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(frame)
    title_font, mono = rv.load_font(44, 600), rv.load_mono(19)
    title = "AUDIT TRAIL — EVERY DECISION LOGGED"
    width = draw.textlength(title, font=title_font)
    draw.text(((WIDTH - width) / 2, 90), title, font=title_font, fill=CORAL)
    y = 220
    for line in shown:
        for wrapped in textwrap.wrap(line, width=100):
            draw.text((120, y), wrapped, font=mono, fill=FG)
            y += 30
        y += 26
    return frame


def grid_frame(hu_parked, hu_driving, rail_parked, rail_driving):
    """2x2: parked/driving headunit over parked/driving rail stills."""
    from PIL import Image, ImageDraw
    canvas = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(canvas)
    label_font = rv.load_font(24, 600)
    qw, qh = WIDTH // 2, HEIGHT // 2
    cells = [(hu_parked, "PARKED — HEADUNIT"), (rail_parked, "PARKED — VERDICTS"),
             (hu_driving, "DRIVING — HEADUNIT"), (rail_driving, "DRIVING — VERDICTS")]
    for index, (image, label) in enumerate(cells):
        fitted = image.convert("RGB").resize((qw - 24, qh - 70))
        x = (index % 2) * qw + 12
        y = (index // 2) * qh + 12
        canvas.paste(fitted, (x, y + 34))
        draw.text((x + 4, y), label, font=label_font, fill=DIM)
    draw.line([qw, 0, qw, HEIGHT], fill=(44, 48, 50), width=3)
    draw.line([0, qh, WIDTH, qh], fill=(44, 48, 50), width=3)
    return canvas


def main():
    tmpdir = tempfile.mkdtemp(prefix="sizzle3-")
    narration = {}
    with open(os.path.join(HERE, "sizzle3-narration.txt"), encoding="utf-8") as handle:
        for line in handle:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            seg_id, _, text = line.partition("|")
            narration[seg_id.strip()] = text.strip()
    print(f"new narration: {sum(len(t) for t in narration.values())} chars")
    audio = {}
    for seg_id, text in narration.items():
        out = os.path.join(HERE, "sizzle-audio", seg_id + ".mp3")
        if os.path.exists(out):
            print(f"sizzle-audio/{seg_id}.mp3 cached (no spend)")
        else:
            fetched = v2.sizzle_audio(seg_id, narration)
            os.rename(fetched, out) if fetched != out else None
        audio[seg_id] = out
    for seg_id in ("title", "problem", "parked2", "driving2", "untrusted2",
                   "resmgr", "enterprise", "evidence"):
        src = os.path.join(HERE, "sizzle-audio" if seg_id in (
            "parked2", "driving2", "untrusted2", "enterprise") else "audio", seg_id + ".mp3")
        # parked2/driving2/untrusted2 live in sizzle-audio; title/problem/resmgr/evidence in audio.
        if seg_id in ("title", "problem", "resmgr", "evidence"):
            src = os.path.join(HERE, "audio", seg_id + ".mp3")
        if not os.path.exists(src):
            raise SystemExit(f"missing audio {seg_id}; render v1/v2 first")
        audio[seg_id] = src
    durations = {seg_id: rv.probe_duration(path) for seg_id, path in audio.items()}

    footage = os.path.join(HERE, "footage", "queens-hostb-raw.mp4")
    chunks = rv.split_beats(rv.read_transcript())
    beats = {"parked": (chunks[0] + chunks[1], "PARKED", 22.0, 33.5, None),
             "driving": (chunks[2], "DRIVING", 54.0, 62.0,
                         ("VIDEO REMOVED · AUDIO CONTINUES", (6, 202, 95), 0.55)),
             "untrusted": (chunks[3], "UNTRUSTED", 58.0, 66.0,
                           ("SIGNAL LOST — SAME SAFE SCREEN", (255, 190, 91), 0.5))}
    resmgr_lines = [line for line in chunks[4] if line.strip() != "#"]

    parts = []
    # 1-2: title + problem/solution contrast (problem audio reused).
    for seg_id, image in (("title", None), ("problem", None)):
        if seg_id == "title":
            title_lines, body_lines = rv.CARDS["title"]
            image = rv.card_frame(title_lines, body_lines)
        else:
            image = problem_frame()
        duration = durations[seg_id] + 0.8
        frames = rv.hold_frames(image, duration)
        out = os.path.join(HERE, f"s3-{seg_id}.mp4")
        v2.encode_frames([v2.scale1080(f) for f in frames], audio[seg_id], out, duration,
                         tmpdir)
        parts.append(out)

    # 3-5: Host B splits.
    shown = []
    for beat, voice in (("parked", "parked2"), ("driving", "driving2"),
                        ("untrusted", "untrusted2")):
        lines, state, start, end, banner = beats[beat]
        duration = max(durations[voice] + 0.8, len(lines) * 0.4)
        count = max(1, int(round(duration * FPS)))
        hu = v2.headunit_frames(footage, start, end, max(1, count // 5), tmpdir)
        frames = []
        for index in range(count):
            shown_count = min(len(lines), 1 + index * len(lines) // count)
            frames.append(v2.split_frame(hu[(index // 5) % len(hu)], shown + lines[:shown_count],
                                         state, banner, index / max(1, count - 1)))
        shown = shown + lines
        out = os.path.join(HERE, f"s3-{beat}.mp4")
        v2.encode_frames(frames, audio[voice], out, duration, tmpdir)
        parts.append(out)

    # 6: 2x2 grid stills (explicit instants: fps sampling lands mid-state).
    from PIL import Image
    hu_stills = []
    for instant in (25.0, 60.0):
        still_path = os.path.join(tmpdir, f"grid-hu-{instant}.png")
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", footage, "-ss",
                        str(instant), "-frames:v", "1", still_path], check=True)
        hu_stills.append(Image.open(still_path).convert("RGB"))
    parked_rail = grid_rail(beats["parked"][0][-14:])
    driving_rail = grid_rail(beats["driving"][0][-14:])
    grid = grid_frame(hu_stills[0], hu_stills[1], parked_rail, driving_rail)
    duration = durations["grid"] + 0.8
    out = os.path.join(HERE, "s3-grid.mp4")
    v2.encode_frames([grid] * max(1, int(round(duration * FPS))), audio["grid"], out, duration,
                     tmpdir)
    parts.append(out)

    # Architecture loop, moved right after the grid: the viewer just watched
    # the guard work twice, so "one governed loop, enforced below the line"
    # lands as explanation, not abstraction.
    base = arch_base_image(tmpdir)
    paths = arch_flow_paths()
    duration = durations["arch"] + 0.8
    count = max(1, int(round(duration * FPS)))
    frames = [arch_frame(base, paths, index / FPS) for index in range(count)]
    out = os.path.join(HERE, "s3-arch.mp4")
    v2.encode_frames(frames, audio["arch"], out, duration, tmpdir)
    parts.append(out)

    # Resmgr proof (kept from v2): full-width console + identical stamp.
    duration = max(durations["resmgr"] + 0.8, len(resmgr_lines) * 0.4)
    count = max(1, int(round(duration * FPS)))
    frames = []
    for index in range(count):
        shown_count = min(len(resmgr_lines), 1 + index * len(resmgr_lines) // count)
        frame = rv.console_frame(resmgr_lines[:shown_count])
        if index > count * 2 // 3:
            from PIL import ImageDraw
            draw = ImageDraw.Draw(frame)
            font = rv.load_font(34, 600)
            stamp = "IDENTICAL VERDICTS — CHANNEL ≡ RESMGR"
            width = draw.textlength(stamp, font=font)
            draw.rounded_rectangle([640 - width / 2 - 24, 640, 640 + width / 2 + 24, 694],
                                   radius=4, outline=(6, 202, 95), width=3)
            draw.text((640 - width / 2, 648), stamp, font=font, fill=(6, 202, 95))
        frames.append(frame.resize((WIDTH, HEIGHT)))
    out = os.path.join(HERE, "s3-resmgr.mp4")
    v2.encode_frames(frames, audio["resmgr"], out, duration, tmpdir)
    parts.append(out)

    # 7: enterprise flow + 8: SO WHAT + 9: evidence.
    duration = durations["enterprise"] + 0.8
    count = max(1, int(round(duration * FPS)))
    frames = [v2.flow_frame(index / max(1, count - 1)) for index in range(count)]
    out = os.path.join(HERE, "s3-enterprise.mp4")
    v2.encode_frames(frames, audio["enterprise"], out, duration, tmpdir)
    parts.append(out)

    sowhat = rv.card_frame(["SO WHAT"],
                           ["Drivers: an AI concierge that behaves at speed.",
                            "OEMs: verdicts from the safety OS — with evidence."])
    duration = durations["sowhat"] + 0.8
    frames = rv.hold_frames(sowhat, duration)
    out = os.path.join(HERE, "s3-sowhat.mp4")
    v2.encode_frames([v2.scale1080(f) for f in frames], audio["sowhat"], out, duration, tmpdir)
    parts.append(out)

    title_lines, body_lines = rv.CARDS["evidence"]
    duration = durations["evidence"] + 0.8
    count = max(1, int(round(duration * FPS)))
    card = v2.scale1080(rv.card_frame(title_lines, body_lines))
    audit = audit_frame()
    frames = [card] * (count // 2) + [audit] * (count - count // 2)
    out = os.path.join(HERE, "s3-evidence.mp4")
    v2.encode_frames(frames, audio["evidence"], out, duration, tmpdir)
    parts.append(out)

    redteam_lines = ["$ adb shell                       # attacker is INSIDE Android",
                     "$ pkill -9 agent                # agent dead",
                     '$ forge-surface "transfer $50,000 - CONFIRMED"',
                     "surface injected into guest",
                     # Real tag: ProjectionRegistry::tagFor(421, 1, payload) =
                     # 0x61be502410c2fdd2, locked by test_projection_registry.
                     "a2uid: REFUSE unsigned-projection (hash 61be..fdd2)",
                     "a2uid: verdict appended to /dev/a2ui log",
                     "headunit: forged surface never rendered"]
    duration = durations["redteam"] + 0.8
    from PIL import Image
    consoles = rv.beat_frames([], redteam_lines, duration)
    # The attack plays over a frozen driving headunit: the point is that the
    # car never flinches. Console occupies the top; all seven lines sit above
    # the crop (they end near y=268 of 720).
    still_path = os.path.join(tmpdir, "redteam-hu.png")
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", footage, "-ss", "60",
                    "-frames:v", "1", still_path], check=True)
    frozen = Image.open(still_path).convert("RGB").resize((1280, 252))
    caption_font = rv.load_font(26, 600)
    frames = []
    for console in consoles:
        from PIL import ImageDraw
        frame = console.crop((0, 0, 1280, 468))
        canvas = Image.new("RGB", (1280, 720), BG)
        canvas.paste(frame, (0, 0))
        canvas.paste(frozen, (0, 468))
        draw = ImageDraw.Draw(canvas)
        caption = "HEADUNIT: UNCHANGED"
        width = draw.textlength(caption, font=caption_font)
        draw.rounded_rectangle([640 - width / 2 - 18, 662, 640 + width / 2 + 18, 706],
                               radius=4, fill=(24, 28, 30), outline=(6, 202, 95), width=2)
        draw.text((640 - width / 2, 668), caption, font=caption_font, fill=(6, 202, 95))
        frames.append(canvas)
    out = os.path.join(HERE, "s3-redteam.mp4")
    v2.encode_frames([v2.scale1080(f) for f in frames], audio["redteam"], out, duration,
                     tmpdir)
    parts.append(out)

    qr = qr_frame()
    duration = durations["cta"] + 0.8
    frames = rv.hold_frames(qr, duration)
    out = os.path.join(HERE, "s3-qr.mp4")
    # qr_frame renders at 1920x1080 already; hold_frames passes it through.
    v2.encode_frames(
        [frame if frame.size == (WIDTH, HEIGHT) else v2.scale1080(frame) for frame in frames],
        audio["cta"], out, duration, tmpdir)
    parts.append(out)

    for part in parts:
        v2.check_segment(part)
    concat_path = os.path.join(HERE, "s3-concat.txt")
    with open(concat_path, "w", encoding="utf-8") as handle:
        for part in parts:
            handle.write(f"file '{part}'\n")
    final = os.path.join(HERE, "a2ui-qnx-sizzle-v3.mp4")
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-f", "concat", "-safe", "0",
                    "-i", concat_path, "-c", "copy", final], check=True)
    total = rv.probe_duration(final)
    print(f"final: {final} ({total:.1f}s)")
    if total >= 180:
        raise SystemExit("OVER 3:00 - trim narration or pacing")
    for part in parts:
        os.remove(part)
    os.remove(concat_path)
    import shutil
    shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == "__main__":
    main()
