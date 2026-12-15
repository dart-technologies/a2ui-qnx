# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""v11 edit points and audio with full-frame AAOS playback and QNX verdicts.

Run with Pillow, qrcode and ffmpeg. The AAOS video and QNX trace are separate
recordings. Frame numbers below refer to the 30 fps v11 master.
"""
import io
import os
import runpy
import subprocess
from functools import lru_cache
from pathlib import Path

import qrcode
from PIL import Image, ImageDraw

os.chdir(Path(__file__).resolve().parent)
v11 = runpy.run_path("render-sizzle-v11.py")
v10 = v11["v10"]
font = lru_cache(None)(v10.rv.load_font)
dark, white, sand, coral = "#181C1E", "#FFFFFF", "#F4EBE1", "#FF443A"
green, orange, red = "#06CA5F", "#FFBE5B", "#E4203C"
panel, rule = "#24292B", "#495052"
master = "a2ui-qnx-sizzle-v11.mp4"
tagline = "Probabilistic UI. Deterministic policy."
slides = {}
# Exact cuts in v11, including the accumulated encoder rounding.
cuts = dict(zip(v11["ORDER"], (0, 204, 249, 359, 404, 594, 733, 983, 1137, 1182,
                              1218, 1416, 1675, 1720, 1992, 2112, 2157, 2224, 2321)))
length = 2492


def start(frame, section="", title="", size=70):
    global im, d
    im = Image.new("RGB", (1920, 1080), dark)
    slides[frame] = im
    d = ImageDraw.Draw(im)
    if section:
        bar(96, 92, 60, 8, coral)
        label(182, 96, section, 30, sand, 500)
    if title:
        label(93, 200, title, size, white, 600)


def label(x, y, text, size=40, color=white, weight=400, limit=None, center=False):
    f = font(size, weight)
    w = d.textlength(text, font=f)
    if center:
        x -= w / 2
    assert x >= 0 and x + w <= 1870 and (limit is None or w <= limit), (text, w, x)
    d.text((x, y), text, font=f, fill=color, anchor="lm")


def bar(x, y, w, h=2, color=rule):
    d.rectangle((x, y, x+w-1, y+h-1), fill=color)


def logo(x, y):
    icon = Image.open("dart-logo.png").convert("RGBA").resize((136, 136))
    im.paste(icon, (x, y), icon)


def chapter(n, request=False, destination=None):
    key = f"ch{n:02d}"
    _, title, sub = v11["CHAPTER_CARDS"][key]
    start(cuts[key])
    label(120, 264, f"0{n}  /  05", 42, sand, 500)
    for i in range(5):
        bar(120+i*338, 349, 320, 8, coral if i == n-1 else rule)
    label(114, 510, title.capitalize(), 132, white, 600)
    if request:
        label(120, 675, f'“{v11["VO"]["request"]}”', 65, sand, 500)
        if destination:
            destination()
        else:
            label(120, 795, route, 36, sand)
    else:
        label(120, 675, sub, 48, sand)


def device_frame(src):
    # Retain all 1080 x 600 pixels, including system status and navigation.
    assert src.size == (1080, 600)
    return src.resize((1188, 660), Image.Resampling.LANCZOS)


@lru_cache(None)
def parked_still():
    data = subprocess.check_output(["ffmpeg", "-v", "error", "-ss", "25",
        "-i", v10.FOOTAGE_V2, "-frames:v", "1", "-f", "image2pipe", "-c:v", "png", "-"])
    return device_frame(Image.open(io.BytesIO(data)).convert("RGB"))


def cover():
    start(0)
    logo(110, 98)
    label(110, 329, "Dart Automotive", 72, sand, 500)
    label(104, 465, "A2UI Policy Runtime", 140, white, 600)
    bar(110, 598, 142, 10, coral)
    label(110, 684, tagline, 62, white, 500)
    label(110, 803, "A QNX-native runtime governs what automotive AI agents can display and do.", 39, sand)


# Directed paths follow the actual proposal, permission, signal and log flows.
flows = [
    ([(568, 375), (842, 375), (842, 625)], sand),
    ([(1078, 625), (1078, 375), (1352, 375)], green),
    ([(568, 757), (698, 757)], orange),
    ([(1222, 757), (1352, 757)], sand),
]


def architecture_nodes():
    for x, y, head, sub in [(96, 287, "AI agent", "Proposes a surface"),
                            (1352, 287, "Head unit", "Renders the projection"),
                            (96, 669, "Vehicle signals", "Trusted driving state"),
                            (1352, 669, "Verdict log", "Audit evidence")]:
        bar(x, y, 472, 176, panel)
        label(x+32, y+57, head, 46, white, 600)
        label(x+32, y+121, sub, 32, sand)
    bar(698, 625, 524, 252, panel)
    bar(698, 625, 524, 8, coral)
    label(960, 694, "a2uid", 56, white, 600, center=True)
    label(960, 762, "Channel IPC   /   /dev/a2ui", 32, sand, center=True)
    for pts, _ in flows:
        d.line(pts, fill=rule, width=5)
        x, y = pts[-1]
        if pts[-2][0] == x:
            d.polygon([(x, y), (x-12, y-20), (x+12, y-20)], fill=sand)
        else:
            d.polygon([(x, y), (x-20, y-12), (x-20, y+12)], fill=sand)
    label(701, 325, "Surface", 30, sand, center=True)
    label(1216, 284, "Projection", 30, sand, center=True)
    label(1216, 324, "+ verdicts", 30, sand, center=True)
    label(960, 949, "Policy runs below the guest. The guest cannot write the mask.", 35, sand, center=True)


def pulse(img, elapsed):
    draw = ImageDraw.Draw(img)
    for i, (pts, color) in enumerate(flows):
        spans = [abs(a-c)+abs(b-dy) for (a,b),(c,dy) in zip(pts, pts[1:])]
        pos = (elapsed + (0, 42, 20, 2)[i]) % 82
        if (i in (2, 3) and pos > 24) or (i < 2 and pos > 40):
            continue
        distance = sum(spans)*pos/(24 if i >= 2 else 40)
        for (x,y), (u,v), span in zip(pts, pts[1:], spans):
            if distance <= span:
                a, b = x+(u-x)*distance/span, y+(v-y)*distance/span
                draw.ellipse((a-9, b-9, a+9, b+9), fill=color)
                break
            distance -= span


def catalog(draw_glyph):
    start(cuts["wall"], "02  /  THE CATALOG", "Imagine anything. Render only this.")
    for i, name in enumerate(v10.CATALOG):
        x, y = 96+i%6*292, 280+i//6*155
        bar(x, y, 268, 141, panel)
        draw_glyph(name, x, y)
        label(x+134, y+110, name, 28, white, center=True)
    label(96, 790, v10.WALL_STRIP[0], 41, white, 500)
    label(96, 850, v10.WALL_STRIP[1], 41, sand)
    label(1290, 790, "18 components fixed at build", 31, sand, 500)
    label(1290, 844, "core/component_type.h", 30, sand)


route = "Hudson Yards    /    Queens Center    /    Elmhurst"


def trip(separate_request=True, route_header=None):
    start(cuts["hinge"], "02  /  THE SAME REQUEST")
    label(96, 175, "One screen brings the trip together.", 62, white, 600)
    label(96, 248, "FIXED CARDS   /   ONE SLOT EACH", 28, sand, 500)
    if route_header:
        route_header()
    else:
        label(636, 248, "COMPOSED TRIP   /   ANDROID AUTOMOTIVE", 28, sand, 500)
    for i, (slot, name) in enumerate([("NAV", "Queens Center"), ("MEDIA", "Dart Disco"),
                                      ("POI", "Taiwanese Gourmet")]):
        y = 283+224*i
        bar(96, y, 496, 212, panel)
        label(126, y+60, slot, 30, sand, 500)
        label(126, y+136, name, 41, white, 600, 455)
    im.paste(parked_still(), (636, 283))
    if not separate_request:
        return
    start(cuts["request"])
    bar(122, 308, 116, 10, coral)
    label(120, 465, "“Take me to Queens Center.”", 105, white, 600)
    label(120, 638, route, 44, sand)


def demo(draw_panel, show_note=True):
    # The recorded evidence in demo/transcript.txt is from a separate QEMU run.
    for frame, driving, count in [(1218, False, 1), (1248, False, 2), (1294, False, 3),
                                  (1308, False, 4), (1416, True, 1), (1436, True, 2),
                                  (1469, True, 3), (1506, True, 4)]:
        start(frame)
        bar(64, 76, 55, 7, coral)
        label(145, 80, "03  /  QUEENS CENTER", 30, sand, 500)
        label(64, 151, "AAOS emulator", 44, white, 600)
        if show_note:
            label(705, 80, "Separate device and QNX recordings", 28, sand)
        context = ("Order confirmed while parked" if driving
                   else "Search, route and pickup in one trip")
        label(613, 152, context, 34, sand, 500)
        draw_panel(driving, count)


def trace_header(driving, source="a2uid   /   queens_run   /   channel",
                 signal="Trusted signal   /   /dev/a2ui_signals"):
    label(1302, 80, "RECORDED QNX VERDICTS", 30, sand, 500)
    label(1300, 151, "Driving" if driving else "Parked", 56, white, 600)
    label(1302, 238, source, 29, sand)
    label(1302, 291, "0x1ff   FULLY_RESTRICTED" if driving else "0x0   BASELINE", 34, white, 500)
    label(1302, 340, signal, 28, sand)


verdicts = {"ALLOW": green, "CONFIRM": orange, "REFUSE": red}


def trace_rows(driving):
    rows = [("Route", "ALLOW"), ("Mute", "ALLOW"),
            ("Search", "HIDDEN" if driving else "ALLOW"),
            ("New orders", "REFUSE" if driving else "CONFIRM")]
    return [(name, result, orange if result == "HIDDEN" else verdicts[result])
            for name, result in rows]


def trace_footer(driving, count):
    label(1302, 825, "Pruned   /   Image, Video, TextField" if driving
          else "Text, Image, Row, Button, Video, TextField", 28, sand, 400, 557)
    if count == 4:
        label(1302, 875, "No confirmation dialog at speed" if driving
              else "Purchase requires driver approval", 29, sand)


def replay(offsets=(0, 64, 163)):
    for count, offset in enumerate(offsets):
        frame = cuts["refusal"] + offset
        start(frame, "04  /  REPLAY TEST     •     a2uid-linux pilot profile",
              "Replay the parked screen while driving.", 64)
        im.paste(parked_still(), (96, 278))
        label(1328, 320, "PARKED INPUT", 29, sand, 500)
        label(1328, 381, "Same bytes, same engine", 37, white, 600)
        for i, (a, b, detail, color) in enumerate([
                ("State check on", "Replay rejected", "superseded-state", red),
                ("State check off", "Replay allowed", "Same bytes admitted", green)][:count]):
            y = 454+233*i
            bar(1328, y, 496, 208, panel)
            bar(1328, y, 9, 208, color)
            label(1363, y+45, a, 31, sand, 500)
            label(1363, y+108, b, 46, white, 600)
            label(1363, y+166, detail, 29, sand)


def evidence(icon=None):
    start(cuts["evidence"], "04  /  QNX 8.0     •     QEMU", "Evidence from the QNX run")
    for i, (metric, desc) in enumerate([("19,032", "Flood transactions"), ("1.079 ms", "Maximum lateness"),
                                        ("0", "Missed deadlines")]):
        x = 96+i*584
        bar(x, 310, 556, 6, rule if i<2 else green)
        if icon:
            icon(i, x+46, 409, 84)
        label(x+(114 if icon else 0), 409, metric, 86, white, 600)
        label(x, 504, desc, 40, sand, 500)
    for i, (a,b) in enumerate([("/dev/a2ui", "Channel and resource manager returned identical verdicts."),
                                ("Verdict log", "Three 8 MiB files with copy rotation."),
                                ("Forgery test", "The guard rejected an unsigned projection.")]):
        y = 652+i*105
        bar(96, y-52, 1728)
        if icon:
            icon(i+3, 126, y, 54)
        label(184 if icon else 96, y, a, 38, white, 600)
        label(596, y, b, 36, sand)
    label(96, 983, "demo/transcript.txt     /     docs/PILOT-RUNBOOK.md", 28, sand)


def adoption(heading, benefit=None):
    if benefit:
        benefit()
    else:
        start(cuts["sowhat"], "05  /  ON THE ROAD")
        label(96, 300, "The AI concierge", 114, white, 600)
        label(96, 433, "the safety OS allows.", 114, white, 600)
        bar(96, 577, 144, 10, coral)
        for i, (a,b) in enumerate([("Drivers", "One trip screen adapts as the car starts moving."),
                                    ("OEMs", "QNX records the verdict for each action.")]):
            label(96, 690+i*99, a, 44, white, 600)
            label(365, 690+i*99, b, 42, sand)
    start(cuts["ladder"], "05  /  ADOPTION", heading, 66)
    for i, (name, sub, live) in enumerate(v11["v9"].LADDER_STEPS_V9):
        x = 96+i*436
        bar(x, 380, 415, 311, panel)
        bar(x, 380, 415, 7, green if live else rule)
        label(x+23, 456, f"0{i+1}", 32, sand, 500)
        label(x+23, 540, name.capitalize(), 42, white, 600, 383)
        label(x+23, 620, sub, 30, sand, 400, 383)
    label(96, 814, "docs/PILOT-RUNBOOK.md", 32, sand)


def codelab_qr():
    qr = qrcode.QRCode(box_size=10, border=5)
    qr.add_data(v11["v5"].CODELAB_URL)
    code = qr.make_image().convert("RGB")
    im.paste(code, (1800-code.width, 480-code.height//2))
    label(1800-code.width//2, 813, "SCAN FOR THE CODELAB", 29, sand, 500, center=True)


def footage():
    # v11's recording at native frame rate. Cut to the actual parked dialog,
    # then switch to the first frame with the Driving pill (source 56.500).
    for source, frames in [(22, 84), (40.35, 114), (56.5, 259)]:
        cmd = ["ffmpeg", "-v", "error", "-ss", str(source), "-i", v10.FOOTAGE_V2,
               "-frames:v", str(frames), "-pix_fmt", "rgb24", "-f", "rawvideo", "-"]
        with subprocess.Popen(cmd, stdout=subprocess.PIPE) as decoder:
            for _ in range(frames):
                pixels = decoder.stdout.read(1080*600*3)
                yield device_frame(Image.frombytes("RGB", (1080, 600), pixels))
            if decoder.wait():
                raise RuntimeError("Could not read AAOS recording")


def pictures(clock, total, inserts=None):
    """Relocate slide reveals with their parent beat, preserving live frame cadence."""
    moved = {}
    for frame, image in slides.items():
        beat = max((k for k in clock if cuts[k] <= frame), key=cuts.get)
        moved[clock[beat] + frame - cuts[beat]] = image
    moved.update(inserts or {})
    assert set(clock.values()) <= moved.keys()
    video = footage()
    for n in range(total):
        if n in moved:
            base = moved[n]
        if clock["arch"] <= n < clock["solved"]:
            pic = base.copy()
            pulse(pic, n-clock["arch"])
        elif clock["parked"] <= n < clock["ch04"]:
            pic = base.copy()
            pic.paste(next(video), (64, 205))
        else:
            pic = base
        yield pic
    assert next(video, None) is None


def encode(output, frames, audio=master):
    audio_codec = ["aac", "-b:a", "160k"] if Path(audio).suffix == ".wav" else ["copy"]
    cmd = ["ffmpeg", "-y", "-v", "error", "-f", "rawvideo", "-pix_fmt", "rgb24",
           "-s", "1920x1080", "-framerate", "30", "-i", "-", "-i", audio,
           "-map", "0:v", "-map", "1:a", "-c:a", *audio_codec, "-c:v", "libx264",
           "-preset", "fast", "-crf", "15", "-pix_fmt", "yuv420p", "-movflags", "+faststart", output]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE) as enc:
        previous = None
        for pic in frames:
            if pic is not previous:
                data = pic.tobytes()
                previous = pic
            enc.stdin.write(data)
        enc.stdin.close()
        if enc.wait():
            raise RuntimeError("Encode failed")


def render(output):
    assert Path("captions.srt").read_text().split() == Path("captions-v12.srt").read_text().split()
    encode(output, pictures(cuts, length))


def sequence(draw_glyph, draw_panel, evidence_icon=None, *, merge_request=False,
             heading=v11["VO"]["ladder"], destination=None, benefit=None,
             replay_scene=replay, evidence_scene=evidence, route_header=None, show_note=True):
    for number in range(1, 6):
        chapter(number, request=merge_request and number == 3, destination=destination)
    catalog(draw_glyph)
    trip(separate_request=not merge_request, route_header=route_header)
    demo(draw_panel, show_note)
    replay_scene()
    evidence_scene(evidence_icon)
    adoption(heading, benefit)
