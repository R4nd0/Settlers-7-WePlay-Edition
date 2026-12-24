"""Figures of the evidence bench: images, flicker, timing and the A/B verdict. No game access."""
import csv
import re

import numpy as np

BT709 = np.array([18, 183, 55], np.uint32)  # B, G, R, as in bench_capture.cpp
GREY_LEVELS = 3    # one flicker reversal: at least this many grey levels each way
CHANGED = 8        # a pixel counts as changed above this difference


def luma(bgra):
    return ((bgra[..., :3].astype(np.uint32) @ BT709 + 128) >> 8).astype(np.uint8)


# ------------------------------------------------------------------ images ---

def flicker(frames, seconds):
    """Pixels whose brightness reverses direction by GREY_LEVELS or more each way.

    Same definition as docs/ON12-STATIC-VIEW-STABILITY.md: drift and a single
    step are no reversal. Returns the figures and the reversals per pixel."""
    low = np.array(frames[0], np.int16)
    high = low.copy()
    direction = np.zeros(low.shape, np.int8)
    count = np.zeros(low.shape, np.uint16)
    for frame in frames[1:]:
        value = np.asarray(frame, np.int16)
        np.minimum(low, value, out=low)
        np.maximum(high, value, out=high)
        rise = (value - low >= GREY_LEVELS) & (direction <= 0)
        fall = (high - value >= GREY_LEVELS) & (direction >= 0) & ~rise
        count += (rise & (direction < 0)) | (fall & (direction > 0))
        direction[rise], direction[fall] = 1, -1
        np.copyto(high, value, where=rise)  # a new direction starts its own extreme
        np.copyto(low, value, where=fall)
    return dict(flicker_pct=100 * float(np.mean(count > 0)),
                flicker_1hz_pct=100 * float(np.mean(count >= max(1.0, seconds)))), count


def blocks(image, size=8):
    """Mean of size x size blocks."""
    height, width = (n // size * size for n in image.shape)
    return image[:height, :width].reshape(height // size, size, width // size, size).mean((1, 3))


def similarity(a, b):
    """Structural similarity of two luma images over 8x8 blocks (1 = equal)."""
    a, b = a.astype(np.float32), b.astype(np.float32)
    ma, mb = blocks(a), blocks(b)
    va, vb, cov = blocks(a * a) - ma * ma, blocks(b * b) - mb * mb, blocks(a * b) - ma * mb
    c1, c2 = 6.5025, 58.5225
    return float(np.mean((2 * ma * mb + c1) * (2 * cov + c2) / ((ma * ma + mb * mb + c1) * (va + vb + c2))))


def sharpness(grey):
    """Mean brightness step between neighbouring pixels: fine detail, but also noise."""
    grey = grey.astype(np.int16)
    return float(np.abs(np.diff(grey, axis=1)).mean() + np.abs(np.diff(grey, axis=0)).mean())


def compare(a, b):
    """Difference of two BGRA images."""
    delta = np.abs(a[..., :3].astype(np.int16) - b[..., :3]).max(-1)
    return dict(diff_mean=float(delta.mean()), diff_changed_pct=100 * float(np.mean(delta > CHANGED)),
                dissimilarity=1 - similarity(luma(a), luma(b)))


def difference_image(a, b, gain=8):
    return np.minimum(np.abs(a[..., 2::-1].astype(np.int16) - b[..., 2::-1]) * gain, 255).astype(np.uint8)


def distance(a, b):
    """Fast distance of two luma images, for pairing frames of one camera path."""
    return float(np.abs(a.astype(np.int16) - b).mean())


def motion_span(frames, smallest=1.0):
    """(first, last) index of the frames in which the camera moves. The reconstruction
    settles for some frames after a move, so only steps like the typical one count."""
    steps = [distance(frames[n], frames[n - 1]) for n in range(1, len(frames))]
    threshold = max(smallest, float(np.percentile(steps, 90)) / 4)
    moving = [n for n, step in enumerate(steps, 1) if step > threshold]
    if not moving:
        raise ValueError('The camera path shows no movement.')
    return moving[0], moving[-1]


def pair(reference, frames, around, radius=8):
    """Index of the frame that shows the reference's camera pose best."""
    first, last = max(0, around - radius), min(len(frames), around + radius + 1)
    return min(range(first, last), key=lambda n: distance(reference, frames[n]))


# ------------------------------------------------------------------ timing ---

def frame_times(path, game='settlers7r.exe'):
    """PresentMon figures: the game's own frames, and the frames the display showed."""
    with open(path, encoding='utf-8-sig', newline='') as source:
        rows = list(csv.DictReader(source))

    def values(rows, key):
        result = []
        for row in rows:
            try:
                result.append(float(row[key]))
            except (KeyError, TypeError, ValueError):
                pass
        return result
    chains = {}
    for row in rows:
        chains.setdefault((row['Application'].lower(), row['ProcessID'], row['SwapChainAddress']), []).append(row)
    if not chains:
        raise ValueError('No presents were captured.')
    shown = max(chains.values(), key=len)
    result = dict(display_sd_ms=float(np.std(values(shown, 'DisplayedTime') or [0])), display_fps=1000 / float(np.mean(values(shown, 'FrameTime'))))
    own = [chain for (name, _, _), chain in chains.items() if name == game]
    if own:
        # Mean without the outer 2 % on each side: one long frame, which every start has now
        # and then, would move the mean of 3 s by up to 0.8 ms. It is reported on its own.
        times = np.sort(values(max(own, key=len), 'FrameTime'))
        cut = len(times) // 50
        result.update(present_mean_ms=float(times[cut:len(times) - cut].mean()), present_p95_ms=float(np.percentile(times, 95)),
                      longest_frame_ms=float(times[-1]), present_fps=1000 / float(times.mean()))
    return result


def host_figures(before, after):
    """Per-frame host timers and FSR/FG counters between two live reports.

    Every "<name>_ticks" counter becomes "<name>_ms", so a new pass timer
    appears without a change here."""
    frames = after.get('presents', 0) - before.get('presents', 0)
    if frames <= 0:
        return {}
    timers, frequency = {}, after.get('automatic_qpc_frequency') or 10_000_000
    for key, value in after.items():
        if key.endswith('_ticks') and isinstance(value, int) and isinstance(before.get(key), int) and value != before[key]:
            timers[re.sub('_ticks$', '_ms', key)] = (value - before[key]) * 1000 / frequency / frames

    def delta(key):
        return after.get(key, 0) - before.get(key, 0)
    return dict(frames=frames, timers=timers, fsr_rejected=max(0, frames - delta('reconstruction_applied')),
                fsr_fallbacks=delta('reconstruction_fallbacks'), fsr_reject_reason=after.get('temporal_reject_reason', 0),
                fg_missing=delta('fg_timeouts') + delta('fg_failures'), camera_changes=delta('pacing_camera_changes'))


# ----------------------------------------------------------------- verdict ---
# measure: (unit, floor, relative floor, direction). A difference counts only
# above FACTOR x the largest spread of identical runs (bench_noise.json, and the
# repeat of A with --full), above the floor and above the share of A.
# direction: -1 lower is better, 0 neither, None image difference to A.
MEASURES = {
    'flicker_pct': ('% of pixels', 0.05, 0.1, -1),
    'flicker_1hz_pct': ('% of pixels', 0.05, 0.1, -1),
    'live_flicker_pct': ('% of pixels', 0.3, 0.3, -1),
    'still_frame_ms': ('ms', 0.5, 0.03, -1),
    'still_gpu_ms': ('ms per frame', 0.25, 0.05, -1),
    'still_cpu_ms': ('ms per frame', 2.0, 0.1, -1),
    'move_frame_ms': ('ms', 0.5, 0.03, -1),
    'move_frame_p95_ms': ('ms', 2.0, 0.1, -1),
    'move_gpu_ms': ('ms per frame', 0.25, 0.05, -1),
    'move_cpu_ms': ('ms per frame', 2.0, 0.1, -1),
    'still_fsr_rejected': ('frames', 0, 0, -1),
    'move_fsr_rejected': ('frames', 2, 0, -1),
    'sharpness': ('grey levels', 0.05, 0.01, 0),
    'average_diff': ('grey levels', 0.1, 0, None),
    'still_diff_mean': ('grey levels', 0.1, 0, None),
    'still_diff_changed_pct': ('% of pixels', 0.2, 0, None),
    'still_dissimilarity': ('1 - SSIM', 0.002, 0, None),
    'path_diff_mean': ('grey levels', 0.1, 0, None),
    'path_diff_changed_pct': ('% of pixels', 0.2, 0, None),
    'path_dissimilarity': ('1 - SSIM', 0.002, 0, None),
}
FACTOR = 1.5


def judge(name, a, b, stored=0.0, repeat=None):
    """One measure of A and B against the stored noise. For image differences a is 0."""
    unit, floor, relative, direction = MEASURES[name]
    noise = max(stored, 0 if repeat is None else abs(repeat - a))
    limit = max(FACTOR * noise, floor, relative * abs(a))
    delta = b - (a if direction is None or repeat is None else (a + repeat) / 2)
    if direction is None:
        verdict = 'changed' if delta > limit else 'same'
    elif abs(delta) <= limit:
        verdict = 'same'
    else:
        verdict = 'changed' if direction == 0 else 'better' if delta * direction > 0 else 'worse'
    # A result this close to its limit deserves a repeat (REMASTER-PLAN.md, test time budget).
    close = direction == -1 and abs(delta) > limit / 2 and abs(abs(delta) - limit) <= 2 * noise
    return dict(unit=unit, a=a, repeat=repeat, b=b, noise=noise, limit=limit, delta=delta, verdict=verdict, close=close)


def conclude(scenes, expect):
    """Gate over all scenes. expect 'same': also no image may change (an effect switched off)."""
    rows = [(scene, name, row['verdict']) for scene, table in scenes.items() for name, row in table.items()]
    failed = [f'{scene}: {name} {verdict}' for scene, name, verdict in rows
              if verdict == 'worse' or (expect == 'same' and verdict != 'same')]
    detected = [f'{scene}: {name} {verdict}' for scene, name, verdict in rows if verdict != 'same']
    close = [f'{scene}: {name}' for scene, table in scenes.items() for name, row in table.items() if row['close']]
    return dict(expect=expect, passed=not failed, failed=failed, detected=detected, close=close)
