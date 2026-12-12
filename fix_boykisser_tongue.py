#!/usr/bin/env python3
"""Inset all boykisser-lick frames so nothing is sliced by the screen edge.

The source GIF is a zoom sequence: in most frames the cat is cropped
by the source frame edges (cheeks/body exit the sides/bottom, the
tongue exits the top during the lick close-ups). Shown fullscreen
that slicing lands right on the monitor bezel and looks broken.
This script scales every frame's full 480x480 canvas down uniformly
(centre-anchored, transparent margin all round) and re-crops, so no
frame touches any canvas edge. Uniform scale preserves the zoom
animation with no size pops between frames.

Run after building the asset, e.g.:
    jumpscare add boykisser-lick ~/gifsearch/boykisser_silly_cat_loop.gif \
        --key-mode flood --loop-min 1 --loop-max 5 --border 4 \
        --fill-polygon '1=...' --fill-polygon '2=...'
    python3 fix_boykisser_tongue.py [path-to-jumpscares/boykisser-lick]
"""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

SCALE = 0.82


def main():
    base = Path(sys.argv[1]) if len(sys.argv) > 1 else \
        Path.home() / ".local/share/jumpscare/jumpscares/boykisser-lick"
    meta_path = base / "meta.json"
    meta = json.loads(meta_path.read_text())
    w, h = meta["source_width"], meta["source_height"]
    small_w, small_h = round(w * SCALE), round(h * SCALE)
    for idx, entry in enumerate(meta["frames"]):
        if not entry:
            continue
        crop = Image.open(base / entry["file"]).convert("RGBA")
        canvas = np.zeros((h, w, 4), dtype=np.uint8)
        arr = np.array(crop)
        canvas[entry["y"]:entry["y"] + entry["h"],
               entry["x"]:entry["x"] + entry["w"]] = arr
        # Give transparent pixels the subject's median colour before
        # resizing, so edge blending cannot pull in black fringing.
        opaque = canvas[:, :, 3] > 16
        if opaque.any():
            fill_rgb = np.median(canvas[opaque][:, :3], axis=0).astype(np.uint8)
            canvas[~opaque, :3] = fill_rgb
        scaled = Image.fromarray(canvas).resize((small_w, small_h),
                                                 Image.LANCZOS)
        out = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        out.alpha_composite(scaled, ((w - small_w) // 2, (h - small_h) // 2))
        out_arr = np.array(out)
        ys, xs = np.where(out_arr[:, :, 3] > 16)
        x0, x1 = int(xs.min()), int(xs.max()) + 1
        y0, y1 = int(ys.min()), int(ys.max()) + 1
        Image.fromarray(out_arr[y0:y1, x0:x1]).save(base / entry["file"],
                                                     optimize=True)
        entry.update({"x": x0, "y": y0, "w": x1 - x0, "h": y1 - y0})
        print(f"frame{idx}: crop x={x0} y={y0} w={x1 - x0} h={y1 - y0} "
              f"margins L{x0} T{y0} R{w - x1} B{h - y1}")
    meta_path.write_text(json.dumps(meta, indent=1) + "\n")
    print("meta.json updated")


if __name__ == "__main__":
    main()
