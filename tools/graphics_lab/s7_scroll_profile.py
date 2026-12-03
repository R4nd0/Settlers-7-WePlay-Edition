"""Arrow-key scroll motion profile of an owned S7 lab client at the desktop.

    python -m tools.graphics_lab.s7_scroll_profile <case> [--trials 24] [--input key|edge|drag] [--output profile.json]

Each trial holds an arrow key for 250 ms (alternating left and right), or with
--input edge moves the mouse cursor to the left or right edge of the game's
client area for 250 ms (edge scrolling) and back to the centre, or with
--input drag drags the mouse 240 px sideways with the middle button held
over 250 ms (camera rotation), and records every desktop update of a 96x96 region for 1.4 s: the time since the
key went down and the mean difference to the previous update. From these
traces it reports when the camera motion starts and when it ends (the last
update whose step exceeds the threshold).

Unlike s7_latency's arrival time, the end of motion does not depend on the
upscaler's temporal history: after the camera stops, FSR keeps sharpening the
image for about a second, which a match against the settled view counts as
movement. Trials without the game in the foreground are reported and skipped.
"""
import argparse
import json
from pathlib import Path
import random
import statistics
import time

import ctypes as c
from ctypes import wintypes as w
import threading

from .s7_latency import KeyScroll, Region, client_centre, focus, game_window, sample, sample_difference, user32
from .s7_lua_bridge import Bridge

THRESHOLDS = (4.0, 8.0)  # mean green difference per update; idle noise stays below 1


class EdgeScroll(threading.Thread):
    """Puts the cursor on one edge of the client area for a moment; sent is that time."""

    def __init__(self, window, right, hold=0.25):
        super().__init__(daemon=True)
        self.window, self.right, self.hold = window, right, hold
        self.sent = None

    def run(self):
        rect = w.RECT()
        user32.GetClientRect(self.window, c.byref(rect))
        edge = w.POINT(rect.right - 1 if self.right else 0, rect.bottom // 2)
        centre = w.POINT(rect.right // 2, rect.bottom // 2)
        user32.ClientToScreen(self.window, c.byref(edge))
        user32.ClientToScreen(self.window, c.byref(centre))
        user32.SetCursorPos(edge.x, edge.y)
        self.sent = time.perf_counter()
        time.sleep(self.hold)
        user32.SetCursorPos(centre.x, centre.y)


class MiddleDrag(threading.Thread):
    """Middle-button drag from the client centre; sent is the first movement."""

    def __init__(self, window, right, hold=0.25, distance=240, steps=25):
        super().__init__(daemon=True)
        self.window, self.right, self.hold, self.distance, self.steps = window, right, hold, distance, steps
        self.sent = None

    def run(self):
        rect = w.RECT()
        user32.GetClientRect(self.window, c.byref(rect))
        centre = w.POINT(rect.right // 2, rect.bottom // 2)
        user32.ClientToScreen(self.window, c.byref(centre))
        user32.SetCursorPos(centre.x, centre.y)
        user32.mouse_event(0x0020, 0, 0, 0, 0)  # MIDDLEDOWN
        time.sleep(0.03)
        step = (self.distance if self.right else -self.distance) // self.steps
        for n in range(self.steps):
            user32.SetCursorPos(centre.x + step * (n + 1), centre.y)
            if n == 0:
                self.sent = time.perf_counter()
            time.sleep(self.hold / self.steps)
        user32.mouse_event(0x0040, 0, 0, 0, 0)  # MIDDLEUP
        user32.SetCursorPos(centre.x, centre.y)


def record(case, trials=24, size=96, seed=3, source='key'):
    bridge = Bridge(case)
    for _ in range(5):
        try:
            bridge.run('focalizer.setLookAt(28000, 87000) focalizer.alpha=0.8')
            break
        except PermissionError:
            time.sleep(0.2)
    time.sleep(1.5)
    window = game_window()
    region = Region(*client_centre(size), size)
    rng = random.Random(seed)
    rows = []
    try:
        for trial in range(trials):
            if user32.GetForegroundWindow() != window:
                focus(window)
                time.sleep(0.5)
            key = (EdgeScroll(window, trial % 2 == 0) if source == 'edge'
                   else MiddleDrag(window, trial % 2 == 0) if source == 'drag'
                   else KeyScroll(0x27 if trial % 2 == 0 else 0x25))
            samples = []
            key.start()
            while key.sent is None:
                time.sleep(0)
            end = key.sent + 1.4
            while time.perf_counter() < end:
                stamp = time.perf_counter()
                samples.append((stamp - key.sent, sample(region.grab())))
            key.join()
            trace, last = [], None
            for stamp, value in samples:
                if last is None or value != last:
                    trace.append((round(stamp * 1000, 2), round(sample_difference(value, last), 2) if last else 0.0))
                    last = value
            rows.append(dict(trial=trial, foreground=user32.GetForegroundWindow() == window, trace=trace))
            time.sleep(rng.uniform(1.1, 1.4))
    finally:
        region.close()
    return rows


def summarize(rows):
    rows = [r for r in rows if r['foreground']]
    noise = [step for r in rows for ms, step in r['trace'] if ms > 1200]
    summary = dict(trials=len(rows), idle_noise_max=max(noise) if noise else None)
    for threshold in THRESHOLDS:
        start = [next((ms for ms, step in r['trace'] if step > threshold), None) for r in rows]
        stop = [max((ms for ms, step in r['trace'] if step > threshold), default=None) for r in rows]
        start = [v for v in start if v is not None]
        stop = [v for v in stop if v is not None]
        key = f'threshold_{threshold:g}'
        summary[key] = dict(start_median_ms=round(statistics.median(start), 1) if start else None,
                            start_mean_ms=round(statistics.fmean(start), 1) if start else None,
                            stop_median_ms=round(statistics.median(stop), 1) if stop else None,
                            stop_mean_ms=round(statistics.fmean(stop), 1) if stop else None)
    return summary


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('case', type=Path)
    p.add_argument('--trials', type=int, default=24)
    p.add_argument('--input', choices=('key', 'edge', 'drag'), default='key', help='arrow keys, mouse edge scrolling or middle-button drag')
    p.add_argument('--output', type=Path)
    args = p.parse_args()
    rows = record(args.case, args.trials, source=args.input)
    summary = dict(input=args.input, **summarize(rows))
    if args.output:
        args.output.write_text(json.dumps(dict(format='s7-scroll-profile-v1', summary=summary, trials=rows)), encoding='utf-8')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
