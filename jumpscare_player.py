#!/usr/bin/env python3
"""Transparent fullscreen overlay player for a single jumpscare run
(Python fallback; the compiled jumpscare_player binary is preferred
on KDE Wayland because it uses a layer-shell surface that can never
take focus and is always on top).

Loads pre-cropped RGBA frames for a named jumpscare, picks a random
monitor (unless told otherwise), shows a frameless always-on-top
transparent window covering that whole screen with
WindowTransparentForInput (empty input region = click-through) and
WA_ShowWithoutActivating, and plays the frames in place. The rest of
the desktop shows through everywhere except where the subject is.
"""
import argparse
import json
import os
import random
import signal
import sys
import time
from pathlib import Path

from PySide6.QtCore import QRectF, Qt, QTimer
from PySide6.QtGui import QImage, QPainter
from PySide6.QtWidgets import QApplication, QWidget

BASE = Path.home() / ".local" / "share" / "jumpscare"
JUMPSCARES = BASE / "jumpscares"
PLAYER_PID = BASE / "player.pid"

DEBUG = os.environ.get("JUMPSCARE_DEBUG", "") in ("1", "true", "yes")


def dbg(msg):
    if DEBUG:
        print(f"[jumpscare-player] {msg}", file=sys.stderr, flush=True)


class Overlay(QWidget):
    def __init__(self, images, offsets, source_w, source_h, flip, parent=None):
        super().__init__(parent)
        self.images = images          # list[QImage | None]
        self.offsets = offsets        # list[dict | None] {x,y,w,h} in source coords
        self.source_w = source_w
        self.source_h = source_h
        self.flip = flip
        self.index = -1

    def paintEvent(self, _event):
        img = self.images[self.index] if 0 <= self.index < len(self.images) else None
        off = self.offsets[self.index] if 0 <= self.index < len(self.offsets) else None
        if img is None or off is None:
            return
        # Uniform (aspect-correct) fit, centred: a square source is
        # scaled by height instead of stretched to the 16:9 screen.
        scale = min(self.width() / self.source_w,
                    self.height() / self.source_h)
        pad_x = (self.width() - self.source_w * scale) / 2
        pad_y = (self.height() - self.source_h * scale) / 2
        x = off["x"]
        if self.flip:
            x = self.source_w - x - off["w"]
        target = QRectF(pad_x + x * scale, pad_y + off["y"] * scale,
                        off["w"] * scale, off["h"] * scale)
        painter = QPainter(self)
        painter.drawImage(target, img, QRectF(img.rect()))
        painter.end()

    # Click-through is primarily done by the empty input region (see
    # WindowTransparentForInput in main); these handlers are a second
    # line of defence so the overlay never consumes input itself.
    def mousePressEvent(self, event):
        event.ignore()

    def mouseReleaseEvent(self, event):
        event.ignore()

    def mouseDoubleClickEvent(self, event):
        event.ignore()

    def mouseMoveEvent(self, event):
        event.ignore()

    def wheelEvent(self, event):
        event.ignore()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--name", required=True)
    parser.add_argument("--screen", type=int, default=None,
                        help="0-based screen index (default: random)")
    parser.add_argument("--direction", choices=("random", "left", "right"),
                        default="random",
                        help="left = original right-to-left run, right = mirrored")
    parser.add_argument("--screenshot", default=None,
                        help="debug: save a grab of the overlay to this PNG path")
    parser.add_argument("--screenshot-at-ms", type=int, default=900)
    args = parser.parse_args()

    folder = JUMPSCARES / args.name
    meta_path = folder / "meta.json"
    if not meta_path.exists():
        print(f"jumpscare player: no such jumpscare: {args.name}", file=sys.stderr)
        return 2
    meta = json.loads(meta_path.read_text())
    fps = float(meta.get("fps") or 30)
    frames_meta = meta["frames"]

    flip = args.direction == "right" or (
        args.direction == "random" and random.random() < 0.5)
    loop_min = max(1, int(meta.get("loop_min") or 1))
    loop_max = max(loop_min, int(meta.get("loop_max") or 1))
    loops = random.randint(loop_min, loop_max)
    dbg(f"loops chosen: {loops} (range {loop_min}-{loop_max})")

    # Preload every cropped frame (already in the right orientation) so
    # playback never stalls on PNG decoding.
    images, offsets = [], []
    for entry in frames_meta:
        if not entry:
            images.append(None)
            offsets.append(None)
            continue
        img = QImage(str(folder / entry["file"]))
        if img.isNull():
            images.append(None)
            offsets.append(None)
            continue
        if flip:
            img = img.flipped(Qt.Orientation.Horizontal)
        images.append(img)
        offsets.append(entry)

    app = QApplication(sys.argv)
    # Let Ctrl-C / SIGTERM stop a foreground `jumpscare run` cleanly.
    signal.signal(signal.SIGINT, lambda *_: app.quit())
    signal.signal(signal.SIGTERM, lambda *_: app.quit())

    screens = app.screens()
    if not screens:
        print("jumpscare player: no screens found", file=sys.stderr)
        return 2
    screen = screens[args.screen] if args.screen is not None and 0 <= args.screen < len(screens) \
        else random.choice(screens)

    window = Overlay(images, offsets, meta["source_width"], meta["source_height"], flip)
    window.setWindowFlags(
        Qt.WindowType.FramelessWindowHint
        | Qt.WindowType.WindowStaysOnTopHint
        | Qt.WindowType.Tool
        | Qt.WindowType.WindowTransparentForInput
    )
    window.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
    window.setAttribute(Qt.WidgetAttribute.WA_NoSystemBackground)
    # Never become the active window / take keyboard focus.
    window.setAttribute(Qt.WidgetAttribute.WA_ShowWithoutActivating, True)
    window.setFocusPolicy(Qt.FocusPolicy.NoFocus)
    window.setWindowTitle(f"jumpscare-overlay-{os.getpid()}")
    window.setGeometry(screen.geometry())

    PLAYER_PID.write_text(str(os.getpid()))

    started = time.monotonic()
    interval_ms = max(1, int(round(1000.0 / fps)))

    def tick():
        idx = int((time.monotonic() - started) * fps)
        if idx >= len(images) * loops:
            app.quit()
            return
        frame_idx = idx % len(images)
        if frame_idx != window.index:
            window.index = frame_idx
            window.update()

    timer = QTimer()
    timer.timeout.connect(tick)
    # No raise_/activateWindow(): the window must sit on top without
    # ever taking focus (absolute guarantee on KDE Wayland comes from
    # the compiled layer-shell player; this is the fallback).
    window.show()
    dbg(f"overlay shown on screen geometry={screen.geometry().getRect()} (python fallback player)")
    timer.start(interval_ms)
    # Hard stop in case the timer ever stalls.
    QTimer.singleShot(int(len(images) * loops / fps * 1000) + 3000, app.quit)

    if args.screenshot:
        def grab():
            window.index = min(int(args.screenshot_at_ms / 1000 * fps), len(images) - 1)
            window.update()
            app.processEvents()
            window.grab().save(args.screenshot)
        QTimer.singleShot(args.screenshot_at_ms, grab)

    app.exec()
    try:
        if PLAYER_PID.read_text().strip() == str(os.getpid()):
            PLAYER_PID.unlink()
    except OSError:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
