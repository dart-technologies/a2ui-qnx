# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Submission edit. Reuses local ElevenLabs takes, never calls the service.
Run python3 demo/render-sizzle-v16.py with ffmpeg, Pillow, qrcode and resvg-py.
"""
from pathlib import Path
import runpy
import tempfile

from PIL import Image, ImageDraw
import sizzle_common as film
from sizzle_common import bar, cuts, dark, green, label, panel, red, rule, sand, start, white, coral

art = runpy.run_path("render-sizzle-v14.py")
edit = runpy.run_path("render-sizzle-v15.py")
FPS = edit["FPS"]
# All visual edits below are in frames. Preserve v15's live demo duration exactly.
durations = {
    "title": 204, "ch01": 78, "gap": 170, "ch02": 78, "arch": 190,
    "solved": 139, "wall": 296, "hinge": 154, "ch03": 120,
    "parked": cuts["driving"]-cuts["parked"], "driving": cuts["ch04"]-cuts["driving"],
    "ch04": 84, "refusal": 315, "ipc": 350, "evidence": 464, "ch05": 80,
    "sowhat": 180, "ladder": 180, "qr": 168,
}
clock = {}
total = 0
for key, hold in durations.items():
    clock[key] = total
    total += hold

# Character alignment from the six replacement takes. Offsets are milliseconds
# relative to the visual cut and to the beginning of the take, respectively.
changes = {
    "gap": ("v16-gap", -1780, [
        (0, "Android Automotive checks apps."),
        (2210, "But when AI builds a screen on the fly,"),
        (4780, "who decides what the driver can do?")]),
    "wall": ("v16-wall", 65, [
        (0, "The AI proposes a layout."),
        (1970, "The car supplies eighteen components\nand a table of actions."),
        (5770, "The Android guest cannot set\nits own driving restrictions.")]),
    "refusal": ("v16-refusal", -1550, [
        (0, "Can a parked screen come back\nwhile driving?"),
        (2900, "In a separate Linux test,\nwe replay the same data twice."),
        (6610, "With the state check on,\nthe guard rejects it."),
        (9030, "With it off, the screen gets through.")]),
    "ipc": ("v16-ipc", 120, [
        (0, "Here is the actual QNX serial log."),
        (3310, "The message channel and the resource\nmanager both refuse the purchase."),
        (7280, "Even if the driving signal is lost,\nthe guard still refuses.")]),
    "evidence": ("v16-evidence", 160, [
        (0, "Why QNX?"),
        (1730, "Real-time scheduling lets critical work\ntake priority."),
        (5420, "In our emulated test,"),
        (6800, "the policy engine handled over\nnineteen thousand transactions."),
        (10770, "The watchdog stayed within its\nfive millisecond budget every time.")]),
    "sowhat": ("v16-benefit", -680, [
        (0, "Drivers keep the route."),
        (1590, "Automakers can change the AI"),
        (3290, "without rewriting the rules\nfor every model.")]),
}


origin, terminus = "Hudson Yards", "Queens Center"


def route_header():
    label(636, 246, "START", 28, sand, 500)
    label(745, 246, origin, 37, white, 600)
    film.d.line((1038, 246, 1305, 246), fill=sand, width=4)
    film.d.line([(1291, 232), (1305, 246), (1291, 260)], fill=sand, width=4)
    label(1350, 246, "END", 28, sand, 500)
    label(1440, 246, terminus, 37, white, 600)


def destination():
    # The source device capture is untouched. This is the chapter graphic.
    label(179, 785, "START", 28, sand, 500)
    label(179, 844, origin, 52, white, 600)
    label(1342, 785, "DESTINATION", 28, sand, 500)
    label(1342, 844, terminus, 52, white, 600)
    film.d.ellipse((121, 798, 157, 834), outline=sand, width=6)
    film.d.ellipse((129, 806, 149, 826), fill=sand)
    film.d.ellipse((1261, 780, 1315, 834), fill=coral)
    film.d.polygon([(1265, 820), (1288, 857), (1311, 820)], fill=coral)
    film.d.ellipse((1278, 797, 1298, 817), fill=dark)
    bar(570, 815, 625, 5, rule)


def replay():
    on, off = changes["refusal"][2][-2:]
    offset = changes["refusal"][1]
    film.replay((0, round((offset+on[0])*FPS/1000), round((offset+off[0])*FPS/1000)))


def recorded_panel(driving, count):
    art["recorded_panel"](driving, count, source="QNX 8.0   /   QEMU   /   a2uid",
                          signal="Simulated driving state   /   trusted")


def benefit():
    start(cuts["sowhat"], "05  /  ON THE ROAD")
    label(96, 311, "Drivers keep the route.", 108, white, 600)
    label(96, 446, "Automakers set the rules.", 108, white, 600)
    bar(96, 590, 144, 10, coral)
    label(96, 705, "A new AI model can propose a different screen.", 48, sand)
    label(96, 775, "The same QNX guard checks its controls and actions.", 48, sand)


def serial_log(icon):
    """Print literal selected lines. Read both interfaces and check parity."""
    raw = Path("transcript.txt").read_text().splitlines()
    def sample(header):
        i = raw.index(header)
        request = raw[i+1:i+7]
        decision = next(x.strip().split(" (")[0] for x in request if "purchase ->" in x)
        return [header, request[1], decision, request[2]]
    chan = sample("demo: driving via channel")
    res = sample("demo: driving via resmgr")
    missing = sample("demo: untrusted reading")
    assert chan[1:] == res[1:] and all("REFUSE" in r[2] for r in [chan, res, missing])
    start(cuts["evidence"], "04  /  QNX 8.0     •     QEMU     /     SERIAL LOG EXCERPTS",
          "Both QNX interfaces refuse the order.", 65)
    for i, lines in enumerate([chan, res, missing]):
        y = 278+202*i
        bar(96, y, 1728, 184, panel)
        bar(96, y, 8, 184, red)
        label(132, y+53, lines[0], 36, white, 600)
        label(961, y+53, lines[1], 30, sand, 500)
        label(132, y+125, lines[2], 38, white, 500)
        label(961, y+125, lines[3], 32, sand)
    label(96, 916, "demo/transcript.txt", 28, sand)


def stress(icon):
    raw = Path("transcript.txt").read_text()
    assert all(s in raw for s in ("100Hz x 1000", "budget 5000us", "19032 transactions",
                                  "max_deadline_late_us=1079 overruns=0 missed=0", "jitter: PASS"))
    start(-1, "04  /  QNX 8.0     •     QEMU     /     REAL-TIME SCHEDULING",
          "A higher-priority watchdog under load", 66)
    for i, (number, text) in enumerate([("19,032", "Policy transactions"),
                                        ("1.079 ms", "Max. watchdog lateness"),
                                        ("0", "Over the 5 ms budget")]):
        x = 96+i*584
        bar(x, 310, 556, 6, green if i == 2 else rule)
        icon(i, x+46, 409, 84)
        label(x+114, 409, number, 86, white, 600)
        label(x, 504, text, 38, sand, 500)
    label(96, 630, "100 Hz watchdog    /    1,000 wakeups    /    SCHED_FIFO", 38, white, 500)
    x, w = 96, 1728
    bar(x, 730, w, 18, rule)
    bar(x+w-4, 708, 4, 62, sand)
    label(x, 808, "0 ms", 32, sand)

    label(1650, 808, "5 ms limit", 34, sand, 500)
    label(96, 884, "qnx/jitter_probe.cc     /     demo/transcript.txt", 28, sand)
    return film.slides.pop(-1)


def build(*, show_note=True):
    # Compare the demo baseline, without generalizing to every AAOS installation.
    art["checks"][:] = [
        ("App declarations", "No per-control app flags.", "Check each proposed control."),
        ("Driving restrictions", "Checks run inside the guest.", "Use trusted driving signals."),
        ("Order requests", "No independent order check.", "Refuse new orders at speed."),
        ("Decision records", "No log outside the guest.", "Record each verdict on QNX."),
    ]
    art["build"](merge_request=True, destination=destination, route_header=route_header, heading="From codelab to production",
                 panel_draw=recorded_panel, replay_scene=replay, evidence_scene=serial_log,
                 benefit=benefit, show_note=show_note)
    return stress(art["evidence_icon"])


def ease(t):
    t = max(0., min(1., t))
    return t*t*t*(10+t*(-15+6*t))


def animate(n, pic):
    # Emphasize each interface and the fallback as they are discussed.
    if clock["ipc"] <= n < clock["evidence"]:
        t = (n-clock["ipc"])/FPS
        if 2.9 < t < 11:
            pic = pic.copy()
            for row, (begin, end) in enumerate([(3, 5.8), (4.3, 6.9), (7.1, 10.9)]):
                amount = ease((t-begin)/.55)*ease((end-t)/.55)
                if amount > 0:
                    yy = 278+202*row
                    area = (104, yy, 1824, yy+184)
                    section = pic.crop(area)
                    pic.paste(Image.blend(section, Image.new("RGB", section.size, white),
                                          amount*.074), area)
    if clock["evidence"] <= n < clock["ch05"]:
        t = (n-clock["evidence"])/FPS
        if t >= 6:
            pic = pic.copy()
            draw = ImageDraw.Draw(pic)
            size = round(1728*1.079/5)
            draw.rectangle((96, 730, 96+round(size*ease((t-6)/1.3)), 747), fill=green)
            if t >= 7.1:
                draw.text((96+size, 808), "1.079 ms", font=film.font(34, 600),
                          fill=white, anchor="mm")
    for i in range(1, 6):
        key = f"ch{i:02d}"
        t = n-clock[key]
        if not 0 <= t < durations[key]:
            continue
        if t < 32 or i == 3:
            pic = pic.copy()
            draw = ImageDraw.Draw(pic)
            x = 120+(i-1)*338
            draw.rectangle((x, 349, x+319, 356), fill=rule)
            draw.rectangle((x, 349, x+round(319*ease(t/32)), 356), fill=coral)
            if i == 3:
                end = 570+round(638*ease((t-10)/52))
                draw.line((570, 817, end, 817), fill=sand, width=5)
                draw.line([(end-17, 801), (end, 817), (end-17, 833)], fill=sand, width=6)
        return pic
    return pic


def source_frames(extra):
    # Map the serial card and the measured results into one formerly silent hold.
    base = {k: n for k,n in clock.items() if k != "ipc"}
    base["evidence"] = clock["ipc"]
    return film.pictures(base, total, {clock["evidence"]: extra})


def frames(extra):
    source = source_frames(extra)
    # A true eased dissolve spans each edit. Shift the two demo transitions
    # into the adjacent dividers so all 457 original AAOS frames stay intact.
    transitions = {}
    width = 20
    for key, frame in clock.items():
        if key in ("title", "driving"):
            continue
        begin = frame-width//2
        if key == "parked":
            begin = frame-width
        elif key == "ch04":
            begin = frame
        transitions[begin] = frame
    stream = iter(enumerate(source))
    previous = None
    for n, pic in stream:
        if n not in transitions:
            previous = animate(n, pic)
            yield previous
            continue
        edge = transitions[n]
        group = [(n, pic)]+[next(stream) for _ in range(width-1)]
        if edge == clock["parked"]:
            # Preview the precise first frame and replay it at its original time.
            k, first = next(stream)
            incoming = first
        else:
            incoming = next(img for k,img in group if k == edge)
        outgoing = previous
        for j, (index, image) in enumerate(group):
            if index < edge:
                outgoing = animate(index, image)
            else:
                incoming = animate(index, image)
            # Soften the overlap so two sets of sharp type never compete.
            mix = ease((j+1)/(width+1))
            blended = Image.blend(outgoing, incoming, mix)
            focus = 4*mix*(1-mix)
            if focus > .025:
                soft = blended.resize((240, 135), Image.Resampling.BOX)
                soft = soft.resize(blended.size, Image.Resampling.BILINEAR)
                blended = Image.blend(blended, soft, .87*focus)
            yield blended
        previous = incoming
        if edge == clock["parked"]:
            yield first


if __name__ == "__main__":
    print({k: round(v/FPS, 2) for k,v in clock.items()}, total/FPS)
    extra = build()
    with tempfile.TemporaryDirectory() as tmp:
        wav = str(Path(tmp)/"narration.wav")
        edit["soundtrack"](wav, clock, total, changes, "captions-v16.srt")
        film.encode("a2ui-qnx-sizzle-v16.mp4", frames(extra), wav)
