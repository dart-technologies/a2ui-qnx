# Copyright (C) 2026 Dart Technologies. Licensed under the Apache License, Version 2.0.
"""Short focus dissolves on the v16 timeline. Use captions-v16.srt unchanged."""
import runpy

from PIL import Image, ImageFilter
import sizzle_common as film

edit = runpy.run_path("render-sizzle-v16.py")
clock, ease = edit["clock"], edit["ease"]
WIDTH = 10  # 1/3 second at 30 fps


def defocus(pic):
    # Preserve the broad shapes and brightness, suppress all readable strokes.
    soft = pic.resize((48, 27), Image.Resampling.BOX).filter(ImageFilter.GaussianBlur(1.45))
    return soft.resize(pic.size, Image.Resampling.BILINEAR)


def dissolve(left, right, t):
    # Dissolve the low-frequency images while handing off the typography
    # in two phases. Only one slide ever contributes sharp detail.
    backdrop = Image.blend(defocus(left), defocus(right), ease(t))
    sharp = left if t < .5 else right
    distance = abs(2*t-1)
    return Image.blend(backdrop, sharp, distance*distance*(3-2*distance))


def frames():
    extra = edit["build"](show_note=False)
    stream = iter(enumerate(edit["source_frames"](extra)))
    # Keep the parked/driving cut exact. The two surrounding transitions
    # use only the dividers' frames, leaving the recording at native speed.
    starts = {}
    for key, cut in clock.items():
        if key not in ("title", "driving"):
            lead = {"parked": WIDTH, "ch04": 0}.get(key, WIDTH//2)
            starts[cut-lead] = lead

    animate = edit["animate"]
    previous = None
    for n, pic in stream:
        if n not in starts:
            previous = animate(n, pic)
            yield previous
            continue
        lead = starts[n]
        count = WIDTH + int(lead == WIDTH)
        group = [animate(n, pic)] + [animate(*next(stream)) for _ in range(count-1)]
        for j in range(WIDTH):
            left = group[min(j, lead-1)] if lead else previous
            right = group[max(j, lead)]
            yield dissolve(left, right, (j+.5)/WIDTH)
        previous = group[-1]
        if lead == WIDTH:
            yield previous


if __name__ == "__main__":
    film.encode("a2ui-qnx-sizzle-v17.mp4", frames(), "a2ui-qnx-sizzle-v16.mp4")
