"""Arrow-key scroll motion profile of an owned S7 lab client at the desktop.

    python -m tools.graphics_lab.s7_scroll_profile <case> [--trials 24] [--output profile.json]

Each trial holds an arrow key for 250 ms (alternating left and right) and
records every desktop update of a 96x96 region for 1.4 s: the time since the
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

from .s7_latency import KeyScroll, Region, client_centre, focus, game_window, sample, sample_difference, user32
from .s7_lua_bridge import Bridge

THRESHOLDS = (4.0, 8.0)  # mean green difference per update; idle noise stays below 1


def record(case, trials=24, size=96, seed=3):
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
            key = KeyScroll(0x27 if trial % 2 == 0 else 0x25)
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
    p.add_argument('--output', type=Path)
    args = p.parse_args()
    rows = record(args.case, args.trials)
    summary = summarize(rows)
    if args.output:
        args.output.write_text(json.dumps(dict(format='s7-scroll-profile-v1', summary=summary, trials=rows)), encoding='utf-8')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
