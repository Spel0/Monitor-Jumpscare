#!/usr/bin/env python3
"""Shift boykisser-lick tongue close-up frames (5 and 6, 0-based) down.

In the source GIF those frames zoom so far into the tongue that it
exits the top of the frame (a U-shaped arc sliced by the frame edge).
Shown fullscreen, the slice sits right at the top bezel of the
monitor and the tongue looks cut off. The lower half of those source
frames is empty background, so the frame content can simply be
shifted down inside the 480x480 canvas: the tongue slice moves into
the frame interior with transparent space above it, at unchanged
size (no animation pop, no invented pixels).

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

SHIFT = 150  # px down within the 480x480 canvas


def main():
    base = Path(sys.argv[1]) if len(sys.argv) > 1 else \
        Path.home() / ".local/share/jumpscare/jumpscares/boykisser-lick"
    meta_path = base / "meta.json"
    meta = json.loads(meta_path.read_text())
    h, w = meta["source_height"], meta["source_width"]
    for idx in (5, 6):
        entry = meta["frames"][idx]
        crop = Image.open(base / entry["file"]).convert("RGBA")
        canvas = np.zeros((h, w, 4), dtype=np.uint8)
        arr = np.array(crop)
        canvas[entry["y"]:entry["y"] + entry["h"],
               entry["x"]:entry["x"] + entry["w"]] = arr
        overflow = canvas[h - SHIFT:]
        assert not (overflow[:, :, 3] > 16).any(), \
            f"frame {idx}: content would be cropped by the shift, aborting"
        shifted = np.zeros_like(canvas)
        shifted[SHIFT:] = canvas[:-SHIFT]
        ys, xs = np.where(shifted[:, :, 3] > 16)
        x0, x1 = int(xs.min()), int(xs.max()) + 1
        y0, y1 = int(ys.min()), int(ys.max()) + 1
        Image.fromarray(shifted[y0:y1, x0:x1]).save(base / entry["file"],
                                                     optimize=True)
        entry.update({"x": x0, "y": y0, "w": x1 - x0, "h": y1 - y0})
        print(f"frame{idx}: shifted down {SHIFT}px, new crop "
              f"x={x0} y={y0} w={x1 - x0} h={y1 - y0}")
    meta_path.write_text(json.dumps(meta, indent=1) + "\n")
    print("meta.json updated")


if __name__ == "__main__":
    main()
