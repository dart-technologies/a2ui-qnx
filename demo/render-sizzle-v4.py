# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Sizzle v4: chaptered story with a cold open and a codelab close.

v3 proved the guard but never showed why A2UI beats fixed template cards,
and the beats ran together with no sequencing. v4 adds: (1) a cold open
that plays one request against fixed cards vs the composed surface, (2)
numbered chapter cards between acts, (3) the differentiation thesis as
on-screen footers (zero TTS cost), (4) a closing QR to the codelab.

Reuses every v3 frame builder and all cached v3 audio. Only the cold-open
line is new voice: a `say` placeholder until the Dec 4 ElevenLabs reset,
then swap sizzle-audio/coldopen.mp3 for the real line and re-render.
Output: demo/a2ui-qnx-sizzle-v4.mp4 (must stay under 3:00).
"""
import importlib.util
import os
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def load_module(name, filename):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, filename))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


v3 = load_module("render_sizzle_v3", "render-sizzle-v3.py")
rv, v2 = v3.rv, v3.v2
WIDTH, HEIGHT, FPS = v3.WIDTH, v3.HEIGHT, v3.FPS
BG, FG, DIM, CORAL, GAIN, ORANGE = v3.BG, v3.FG, v3.DIM, v3.CORAL, v3.GAIN, v3.ORANGE

CODELAB_URL = "https://github.com/dart-technologies/a2ui-qnx/blob/main/codelab/README.md"
COLDOPEN_TEXT = (
    "Ask today's built-in assistant for the whole trip — route, pickup, video, dinner. "
    "Fixed cards can't compose it. Watch the same request as one composed surface — "
    "then watch it behave at speed."
)
THESIS = "AI-DRIVEN LAYOUT — GUARDRAILS ANDROID CAN'T BYPASS"


def say_placeholder(text, out_mp3, tmpdir):
    """Placeholder voice via macOS `say` (cold open only, until Dec 4)."""
    aiff = os.path.join(tmpdir, "coldopen.aiff")
    subprocess.run(["say", "-v", "Samantha", "-o", aiff, text], check=True)
    subprocess.run(
        ["ffmpeg", "-y", "-v", "error", "-i", aiff, "-ar", "44100", "-ac", "2", out_mp3],
        check=True,
    )
    return out_mp3


def silence_mp3(out, seconds):
    subprocess.run(
        ["ffmpeg", "-y", "-v", "error", "-f", "lavfi", "-i",
         f"anullsrc=r=44100:cl=stereo:d={seconds}", "-c:a", "libmp3lame", out],
        check=True,
    )
    return out


def chapter_frame(num, title, sub):
    """2s interstitial: 01 · THE REQUEST / sub-line. Native 1080p."""
    from PIL import Image, ImageDraw

    frame = Image.new("RGB", (WIDTH, HEIGHT), BG)
    draw = ImageDraw.Draw(frame)
    num_font, title_font, sub_font = rv.load_font(34, 600), rv.load_font(72, 600), rv.load_font(
        30, 400
    )
    num_text = f"{num:02d}"
    width = draw.textlength(num_text, font=num_font)
    draw.text(((WIDTH - width) / 2, 400), num_text, font=num_font, fill=CORAL)
    width = draw.textlength(title, font=title_font)
    draw.text(((WIDTH - width) / 2, 460), title, font=title_font, fill=FG)
    width = draw.textlength(sub, font=sub_font)
    draw.text(((WIDTH - width) / 2, 570), sub, font=sub_font, fill=DIM)
    return frame


def footer_draw(frame):
    """Stamp the thesis footer on a 1080p frame (in place)."""
    from PIL import ImageDraw

    draw = ImageDraw.Draw(frame)
    font = rv.load_font(24, 400)
    width = draw.textlength(THESIS, font=font)
    draw.text(((WIDTH - width) / 2, HEIGHT - 60), THESIS, font=font, fill=DIM)
    return frame


def qr_frame_codelab():
    """Closing QR: same layout as v3, aimed at the codelab."""
    import qrcode
    from PIL import Image, ImageDraw

    qr = qrcode.QRCode(box_size=10, border=2)
    qr.add_data(CODELAB_URL)
    code = qr.make_image().convert("RGB")
    frame = Image.new("RGB", (WIDTH, HEIGHT), BG)
    frame.paste(code, ((WIDTH - code.size[0]) // 2, 200))
    draw = ImageDraw.Draw(frame)
    title_font, body_font = rv.load_font(54, 600), rv.load_font(26, 400)
    title = "SCAN TO LEARN MORE"
    width = draw.textlength(title, font=title_font)
    draw.text(((WIDTH - width) / 2, 90), title, font=title_font, fill=CORAL)
    width = draw.textlength(CODELAB_URL, font=body_font)
    draw.text(((WIDTH - width) / 2, 200 + code.size[1] + 30), CODELAB_URL,
              font=body_font, fill=DIM)
    return footer_draw(frame)


def coldopen_frame(hu_still):
    """Split: generic fixed-card column vs the real composed surface. 720p."""
    from PIL import Image, ImageDraw

    W, H = 1280, 720
    canvas = Image.new("RGB", (W, H), BG)
    draw = ImageDraw.Draw(canvas)
    banner_font, card_font, small_font = rv.load_font(30, 600), rv.load_font(24, 600), rv.load_font(
        20, 400
    )
    banner = "THE SAME REQUEST"
    width = draw.textlength(banner, font=banner_font)
    draw.text(((W - width) / 2, 24), banner, font=banner_font, fill=FG)
    # LEFT: three fixed template slots that cannot compose the trip.
    cards = [("NAV", "Queens Center", "Route preview only"),
             ("MEDIA", "Dart Disco", "Playback only"),
             ("POI", "Taiwanese Gour…", "Details truncated")]
    y = 100
    for slot, name, note in cards:
        draw.rounded_rectangle([40, y, 600, y + 150], radius=8, outline=DIM, width=2)
        draw.text((70, y + 18), slot, font=small_font, fill=ORANGE)
        draw.text((70, y + 52), name, font=card_font, fill=FG)
        draw.text((70, y + 96), note, font=small_font, fill=DIM)
        y += 175
    label = "FIXED CARDS — ONE SLOT EACH"
    draw.text((40, H - 56), label, font=small_font, fill=DIM)
    # RIGHT: the composed surface (real headunit still).
    right = hu_still.resize((600, 525))
    canvas.paste(right, (640, 100))
    draw.text((640, H - 56), "COMPOSED — ONE SURFACE", font=small_font, fill=GAIN)
    return canvas


def add_chapter(parts, num, title, sub, tmpdir, silence):
    image = chapter_frame(num, title, sub)
    duration = 2.0
    out = os.path.join(HERE, f"s4-ch{num:02d}.mp4")
    v2.encode_frames([image] * max(1, int(round(duration * FPS))), silence, out, duration,
                     tmpdir)
    parts.append(out)


def main():
    tmpdir = tempfile.mkdtemp(prefix="sizzle4-")
    # Audio: all v3 lines cached; only the cold open is new (`say` for now).
    narration = {}
    with open(os.path.join(HERE, "sizzle3-narration.txt"), encoding="utf-8") as handle:
        for line in handle:
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            seg_id, _, text = line.partition("|")
            narration[seg_id.strip()] = text.strip()
    audio = {}
    for seg_id in narration:
        out = os.path.join(HERE, "sizzle-audio", seg_id + ".mp3")
        if not os.path.exists(out):
            raise SystemExit(f"missing cached audio {seg_id}; render v3 first")
        print(f"sizzle-audio/{seg_id}.mp3 cached (no spend)")
        audio[seg_id] = out
    for seg_id in ("title", "problem", "parked2", "driving2", "untrusted2",
                   "resmgr", "enterprise", "evidence"):
        if seg_id in ("title", "problem", "resmgr", "evidence"):
            src = os.path.join(HERE, "audio", seg_id + ".mp3")
        else:
            src = os.path.join(HERE, "sizzle-audio", seg_id + ".mp3")
        if not os.path.exists(src):
            raise SystemExit(f"missing audio {seg_id}; render v1/v2 first")
        audio[seg_id] = src
    coldopen_mp3 = os.path.join(HERE, "sizzle-audio", "coldopen.mp3")
    if os.path.exists(coldopen_mp3):
        print("sizzle-audio/coldopen.mp3 cached (real voice or prior placeholder)")
    else:
        say_placeholder(COLDOPEN_TEXT, coldopen_mp3, tmpdir)
        print("coldopen: `say` placeholder (swap for ElevenLabs after Dec 4)")
    audio["coldopen"] = coldopen_mp3
    silence = silence_mp3(os.path.join(tmpdir, "silence.mp3"), 2.0)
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
    # Ch 1: THE REQUEST — cold open (fixed cards vs composed surface).
    add_chapter(parts, 1, "THE REQUEST", "one trip, asked once", tmpdir, silence)
    from PIL import Image

    still_path = os.path.join(tmpdir, "coldopen-hu.png")
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", footage, "-ss", "25",
                    "-frames:v", "1", still_path], check=True)
    coldopen = coldopen_frame(Image.open(still_path).convert("RGB"))
    duration = durations["coldopen"] + 0.8
    out = os.path.join(HERE, "s4-coldopen.mp4")
    v2.encode_frames([v2.scale1080(coldopen)] * max(1, int(round(duration * FPS))),
                     audio["coldopen"], out, duration, tmpdir)
    parts.append(out)

    # Ch 2: PARKED — title + problem contrast + parked split.
    add_chapter(parts, 2, "PARKED", "the full concierge, governed", tmpdir, silence)
    for seg_id, image in (("title", None), ("problem", None)):
        if seg_id == "title":
            # Automotive framing (v3's card says "Port of ..."): product, not port.
            title_lines = ["a2ui-qnx"]
            body_lines = ["The safety guard for AI-designed dashboards",
                          "Verdicts from QNX — enforced below Android",
                          "github.com/dart-technologies/a2ui-qnx"]
            image = footer_draw(v2.scale1080(rv.card_frame(title_lines, body_lines)))
        else:
            image = v2.scale1080(v3.problem_frame())
        duration = durations[seg_id] + 0.8
        frames = rv.hold_frames(image, duration)
        out = os.path.join(HERE, f"s4-{seg_id}.mp4")
        v2.encode_frames(
            [f if f.size == (WIDTH, HEIGHT) else v2.scale1080(f) for f in frames],
            audio[seg_id], out, duration, tmpdir)
        parts.append(out)

    shown = []
    for beat, voice in (("parked", "parked2"),):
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
        out = os.path.join(HERE, f"s4-{beat}.mp4")
        v2.encode_frames(frames, audio[voice], out, duration, tmpdir)
        parts.append(out)

    # Ch 3: DRIVING — driving + untrusted splits.
    add_chapter(parts, 3, "DRIVING", "the same surface, quieted", tmpdir, silence)
    for beat, voice in (("driving", "driving2"), ("untrusted", "untrusted2")):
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
        out = os.path.join(HERE, f"s4-{beat}.mp4")
        v2.encode_frames(frames, audio[voice], out, duration, tmpdir)
        parts.append(out)

    # Ch 4: ONE ENGINE — 2x2 grid + architecture loop.
    add_chapter(parts, 4, "ONE ENGINE", "four views, one loop", tmpdir, silence)
    hu_stills = []
    for instant in (25.0, 60.0):
        still_path = os.path.join(tmpdir, f"grid-hu-{instant}.png")
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", footage, "-ss",
                        str(instant), "-frames:v", "1", still_path], check=True)
        hu_stills.append(Image.open(still_path).convert("RGB"))
    parked_rail = v3.grid_rail(beats["parked"][0][-14:])
    driving_rail = v3.grid_rail(beats["driving"][0][-14:])
    grid = v3.grid_frame(hu_stills[0], hu_stills[1], parked_rail, driving_rail)
    duration = durations["grid"] + 0.8
    out = os.path.join(HERE, "s4-grid.mp4")
    v2.encode_frames([grid] * max(1, int(round(duration * FPS))), audio["grid"], out, duration,
                     tmpdir)
    parts.append(out)

    base = v3.arch_base_image(tmpdir)
    paths = v3.arch_flow_paths()
    duration = durations["arch"] + 0.8
    count = max(1, int(round(duration * FPS)))
    frames = [footer_draw(v3.arch_frame(base, paths, index / FPS)) for index in range(count)]
    out = os.path.join(HERE, "s4-arch.mp4")
    v2.encode_frames(frames, audio["arch"], out, duration, tmpdir)
    parts.append(out)

    # Ch 5: PROOF — resmgr + enterprise + SO WHAT + evidence.
    add_chapter(parts, 5, "PROOF", "same verdicts, every seam", tmpdir, silence)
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
    out = os.path.join(HERE, "s4-resmgr.mp4")
    v2.encode_frames(frames, audio["resmgr"], out, duration, tmpdir)
    parts.append(out)

    duration = durations["enterprise"] + 0.8
    count = max(1, int(round(duration * FPS)))
    frames = [v2.flow_frame(index / max(1, count - 1)) for index in range(count)]
    out = os.path.join(HERE, "s4-enterprise.mp4")
    v2.encode_frames(frames, audio["enterprise"], out, duration, tmpdir)
    parts.append(out)

    sowhat = rv.card_frame(["SO WHAT"],
                           ["Drivers: an AI concierge that behaves at speed.",
                            "OEMs: verdicts from the safety OS — with evidence."])
    duration = durations["sowhat"] + 0.8
    frames = rv.hold_frames(sowhat, duration)
    out = os.path.join(HERE, "s4-sowhat.mp4")
    v2.encode_frames([v2.scale1080(f) for f in frames], audio["sowhat"], out, duration, tmpdir)
    parts.append(out)

    title_lines, body_lines = rv.CARDS["evidence"]
    duration = durations["evidence"] + 0.8
    count = max(1, int(round(duration * FPS)))
    card = v2.scale1080(rv.card_frame(title_lines, body_lines))
    audit = v3.audit_frame()
    frames = [card] * (count // 2) + [audit] * (count - count // 2)
    out = os.path.join(HERE, "s4-evidence.mp4")
    v2.encode_frames(frames, audio["evidence"], out, duration, tmpdir)
    parts.append(out)

    # Ch 6: UNDER ATTACK — red-team spike over a frozen headunit.
    add_chapter(parts, 6, "UNDER ATTACK", "compromise Android itself", tmpdir, silence)
    redteam_lines = ["$ adb shell                       # attacker is INSIDE Android",
                     "$ pkill -9 agent                # agent dead",
                     '$ forge-surface "transfer $50,000 - CONFIRMED"',
                     "surface injected into guest",
                     "a2uid: REFUSE unsigned-projection (hash 61be..fdd2)",
                     "a2uid: verdict appended to /dev/a2ui log",
                     "headunit: forged surface never rendered"]
    duration = durations["redteam"] + 0.8
    consoles = rv.beat_frames([], redteam_lines, duration)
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
    out = os.path.join(HERE, "s4-redteam.mp4")
    v2.encode_frames([v2.scale1080(f) for f in frames], audio["redteam"], out, duration,
                     tmpdir)
    parts.append(out)

    # Ch 7: BUILD IT — codelab close.
    add_chapter(parts, 7, "BUILD IT", "the codelab runs all of this", tmpdir, silence)
    qr = qr_frame_codelab()
    duration = durations["cta"] + 0.8
    frames = rv.hold_frames(qr, duration)
    out = os.path.join(HERE, "s4-qr.mp4")
    v2.encode_frames(
        [frame if frame.size == (WIDTH, HEIGHT) else v2.scale1080(frame) for frame in frames],
        audio["cta"], out, duration, tmpdir)
    parts.append(out)

    for part in parts:
        v2.check_segment(part)
    concat_path = os.path.join(HERE, "s4-concat.txt")
    with open(concat_path, "w", encoding="utf-8") as handle:
        for part in parts:
            handle.write(f"file '{part}'\n")
    final = os.path.join(HERE, "a2ui-qnx-sizzle-v4.mp4")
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
