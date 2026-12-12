# Monitor-Jumpscare

Random transparent jumpscare on a random monitor, for KDE Plasma (Wayland).

A keyed-out subject (bundled: a running skeleton and the boykisser
cat) suddenly appears/runs *across* one of your monitors — over
whatever is on screen — at random intervals, in a random direction,
then disappears. It never takes
keyboard focus, stays on top of other windows, and mouse clicks pass
straight through it.

## Requirements

- KDE Plasma 6 / KWin Wayland (the no-focus/always-on-top behaviour
  relies on wlr-layer-shell; see below)
- `python3` with PySide6 (fallback player, and the `add` builder)
- `ffmpeg` / `ffprobe` and `yt-dlp` (building new jumpscares from videos/GIFs/URLs)
- Optional, for the compiled player: `g++`, Qt 6 dev headers
  (`pkg-config Qt6Widgets`), and LayerShellQt (`-lLayerShellQtInterface`).
  Without it, the Python fallback player is used.

## Install

```sh
./install.sh
```

This installs the `jumpscare` command to `~/.local/bin/`, the players
and bundled jumpscare(s) to `~/.local/share/jumpscare/`, writes a
default config if none exists, and builds the compiled layer-shell
player when a toolchain is available. Existing jumpscares/config are
not overwritten.

## Usage (in Konsole)

```fish
jumpscare on                    # start firing at random intervals
jumpscare off                   # stop (also stops a scare in progress)
jumpscare run                   # test-fire one scare now (random from active pool)
jumpscare run skeleton          # test-fire a specific jumpscare
jumpscare use skeleton          # select a single jumpscare (pool of one)
jumpscare set-active "skeleton, boykisser-lick"
                                # randomly pick one of these per scare
jumpscare use                   # list jumpscares (+ selected / active pool)
jumpscare list                  # same
jumpscare status                # on/off, selected, next-scare countdown
```

Each scare picks a random monitor, a random direction
(left-to-right or right-to-left) and one jumpscare at random from
the active pool, plays it once (some jumpscares loop a random
1–5 times — see below), then closes. Frames are scaled uniformly
(aspect-correct, centred), so non-16:9 sources are not stretched.

Default interval is a random 60–300 seconds. Change it with
`jumpscare on --min 30 --max 120`, or edit `min_interval` /
`max_interval` in `~/.local/share/jumpscare/config.json`
(then `jumpscare off` + `jumpscare on` to apply).

Nothing runs at login/boot; it only fires while `jumpscare on` is
active in the desktop session.

## How it works

- **Scheduler:** a small daemon (`jumpscare on`) sleeps a random
  interval, then launches the player once; config is re-read for
  every scare, so `jumpscare use <name>` and
  `jumpscare set-active "..."` apply to the next one (a daemon
  started by an older version needs `jumpscare off` + `on` to load
  new code).
- **Player (preferred):** `jumpscare_player.cpp` builds to a Qt
  binary that shows the frames on a **wlr-layer-shell surface in the
  Overlay layer** with **keyboard interactivity None** and
  **activate-on-show disabled**, anchored to the chosen output, with
  an **empty input region**. Layer surfaces are not toplevels: they
  cannot take keyboard focus, are composited above all windows, and
  with no input region clicks pass through to the window below.
  (A plain Qt window *does* steal focus on KWin when it maps —
  tested — hence the layer-shell player.)
- **Fallback player:** `jumpscare_player.py`, same playback with
  Qt's frameless stays-on-top / transparent-for-input /
  show-without-activating flags. Used automatically when the
  compiled binary is missing.
- **Frames:** each jumpscare is pre-keyed RGBA PNGs cropped to the
  subject's bounding box, with offsets (and optional random loop
  range) in `meta.json`. Green screen is removed with ffmpeg
  `chromakey` + `despill`; near-white subjects on near-white
  backgrounds (e.g. GIFs) use `--key-mode flood`, which removes the
  border-connected background while keeping the subject's enclosed
  fill.

## Adding your own jumpscare

Build one from a green-screen video file or a YouTube URL, optionally
a start/end section in seconds:

```fish
jumpscare add <name> <video-or-url> [start] [end] [options]
jumpscare add clown https://www.youtube.com/watch?v=... 3 5
jumpscare add dancer ~/Videos/dance.webm --crop 2546:1432:8:6
jumpscare use clown
jumpscare run clown
```

Options: `--crop W:H:X:Y` (drop black borders), `--width N`
(downscale), `--no-key` (opaque video, no chroma keying),
`--key-color 0x00d500`, `--similarity 0.18`, `--despill green|blue`,
`--key-mode flood` (border-connected background removal for
white-on-near-white subjects; see `--flood-tolerance`),
`--loop-min/--loop-max` (repeat the clip a random number of times
per scare). `jumpscare add -h` for details. Remove a jumpscare by
deleting its folder under `jumpscares/` and selecting another with
`jumpscare use`. GIF files work as sources too.

## Bundled jumpscares

- `skeleton` — 0:00–0:02 of
  <https://www.youtube.com/watch?v=lG2phD59-hM> ("running skeleton
  green screen"), chroma-keyed to transparency. The skeleton is
  visible for roughly 0:00.25–0:01.23 of that section (it enters
  from one edge, crosses, and exits); the rest of the 2 s window is
  transparent. The source clip is silent.
- `boykisser-lick` — `boykisser_silly_cat_loop.gif` (480×480,
  11 frames at 10 fps), flood-keyed so only the white cat shows.
  Two zoom-transition frames have their fill restored with
  `--fill-polygon` (the head outline is cropped off-frame there,
  so fill and background form one connected white region). All
  frames are inset (scaled 0.82×, centred;
  `fix_boykisser_tongue.py`) so no part of the cat is sliced by
  the screen edges during the zoom/lick sequence — the source
  crops it at the frame edges in most frames. Loops a random
  1–5 times per scare (1.1 s per loop).

## Layout

```
Monitor-Jumpscare/
├── jumpscare               # CLI + scheduler daemon + jumpscare builder
├── jumpscare_player.cpp    # compiled layer-shell player (source)
├── jumpscare_player.py     # Python fallback player
├── jumpscares/
│   ├── skeleton/           # meta.json + cropped RGBA frames/ + source.webm
│   └── boykisser-lick/     # meta.json + cropped RGBA frames/ + source.gif
├── install.sh
└── README.md
```

Installed runtime files live in `~/.local/share/jumpscare/`
(`config.json`, `jumpscares/<name>/`, `daemon.log`, pid/state files).
To uninstall: `jumpscare off`, then delete `~/.local/bin/jumpscare`
and `~/.local/share/jumpscare/`.

## Building the player manually

```sh
g++ -O2 -std=c++17 -fPIC -Wall -o ~/.local/share/jumpscare/jumpscare_player \
    jumpscare_player.cpp \
    $(pkg-config --cflags --libs Qt6Widgets Qt6Gui Qt6Core) \
    -I/usr/include/LayerShellQt -lLayerShellQtInterface
```
