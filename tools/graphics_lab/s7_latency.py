"""Camera-jump latency of an owned S7 lab client, measured at the desktop.

    python -m tools.graphics_lab.s7_latency <case> [--trials 40] [--input lua|key] [--keep-focus] [--output report.json]

Each trial moves the camera to a distant point through the Lua bridge (the
chunk runs on the game's main thread between two frames, where the game also
reads its input) and polls a small screen region with GDI until its content
changes, then keeps sampling until the region shows the settled target view.
Per trial:

  latency_ms  request written -> first changed pixels on the desktop (with
              frame generation this can be a generated in-between frame)
  arrival_ms  request written -> the region matches the settled view and stays
              there (the moment the jump looks complete)
  bridge_ms   request written -> bridge answer file (written after the frame
              that ran the chunk; diagnostic only)

--input key scrolls with the arrow keys instead (a real keyboard event held
for 250 ms, alternating left and right); latency_ms then starts at the key
press and contains no bridge pickup, and arrival_ms is the end of the scroll.
--keep-focus brings the game window to the foreground before every trial.

latency_ms (Lua input) contains the bridge pickup (its worker polls every 25 ms, then
waits for the next empty message queue -- like input that arrives at a random
time and is read at the next frame), the game frame, GPU, upscaling, the
frame-generation queue, pacing and desktop composition. It does not include
mouse or OS input handling, and the desktop copy reflects DWM composition, so
the absolute value is an approximation; differences between runs of the same
tool on the same display are the intended use.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import random
import statistics
import struct
import threading
import time

from .s7_lua_bridge import REQUEST, Bridge

user32, gdi32 = c.WinDLL('user32', use_last_error=True), c.WinDLL('gdi32', use_last_error=True)
user32.GetDC.restype = w.HDC
user32.GetDC.argtypes = [w.HWND]
user32.ReleaseDC.argtypes = [w.HWND, w.HDC]
gdi32.CreateCompatibleDC.restype = w.HDC
gdi32.CreateCompatibleDC.argtypes = [w.HDC]
gdi32.CreateDIBSection.restype = w.HBITMAP
gdi32.CreateDIBSection.argtypes = [w.HDC, c.c_void_p, w.UINT, c.POINTER(c.c_void_p), w.HANDLE, w.DWORD]
gdi32.SelectObject.restype = w.HGDIOBJ
gdi32.SelectObject.argtypes = [w.HDC, w.HGDIOBJ]
gdi32.BitBlt.argtypes = [w.HDC, c.c_int, c.c_int, c.c_int, c.c_int, w.HDC, c.c_int, c.c_int, w.DWORD]
gdi32.DeleteObject.argtypes = [w.HGDIOBJ]
gdi32.DeleteDC.argtypes = [w.HDC]
SRCCOPY = 0x00CC0020
WINDOW_TITLE = 'Settlers 7 Window'


class Region:
    """GDI copy of a small desktop rectangle into a 32-bit DIB."""

    def __init__(self, x, y, size):
        self.x, self.y, self.size = x, y, size
        self.screen = user32.GetDC(None)
        self.memory = gdi32.CreateCompatibleDC(self.screen)
        header = struct.pack('<IiiHHIIiiII', 40, size, -size, 1, 32, 0, 0, 0, 0, 0, 0)
        self.bits = c.c_void_p()
        self.bitmap = gdi32.CreateDIBSection(self.memory, header, 0, c.byref(self.bits), None, 0)
        if not self.bitmap:
            raise OSError('CreateDIBSection failed.')
        gdi32.SelectObject(self.memory, self.bitmap)
        self.length = size * size * 4

    def grab(self):
        if not gdi32.BitBlt(self.memory, 0, 0, self.size, self.size, self.screen, self.x, self.y, SRCCOPY):
            raise OSError('BitBlt failed.')
        return c.string_at(self.bits, self.length)

    def close(self):
        gdi32.DeleteObject(self.bitmap)
        gdi32.DeleteDC(self.memory)
        user32.ReleaseDC(None, self.screen)


def sample(raw):
    """Green channel of every 4th pixel."""
    return raw[1::16]


def difference(a, b):
    """Mean absolute difference of the green channel, sampled every 4th pixel."""
    return sample_difference(sample(a), sample(b))


def sample_difference(a, b):
    return sum(abs(x - y) for x, y in zip(a, b)) / len(a)


def game_window():
    window = user32.FindWindowW(None, WINDOW_TITLE)
    if not window:
        raise RuntimeError('Game window not found.')
    return window


def client_centre(size):
    window = game_window()
    rect = w.RECT()
    user32.GetClientRect(window, c.byref(rect))
    point = w.POINT(rect.right // 2, rect.bottom * 2 // 5)
    user32.ClientToScreen(window, c.byref(point))
    return point.x - size // 2, point.y - size // 2


def focus(window):
    """Alt tap, then SetForegroundWindow (allowed after a keyboard event)."""
    for _ in range(5):
        user32.keybd_event(0x12, 0, 0, 0)
        user32.keybd_event(0x12, 0, 2, 0)
        user32.SetForegroundWindow(window)
        time.sleep(0.05)
        if user32.GetForegroundWindow() == window:
            return True
    return False


class KeyScroll(threading.Thread):
    """Holds an arrow key for a moment; sent is the key-down time."""

    def __init__(self, key, hold=0.25):
        super().__init__(daemon=True)
        self.key, self.hold = key, hold
        self.sent = None
        self.answered = None

    def run(self):
        scan = user32.MapVirtualKeyW(self.key, 0)
        user32.keybd_event(self.key, scan, 1, 0)  # extended key down
        self.sent = time.perf_counter()
        time.sleep(self.hold)
        user32.keybd_event(self.key, scan, 1 | 2, 0)


class Chunk(threading.Thread):
    """Writes one bridge request and timestamps its answer (polled every 0.5 ms)."""

    def __init__(self, bridge, code):
        super().__init__(daemon=True)
        self.bridge, self.code = bridge, code.encode('utf-8')
        self.sent = self.answered = None

    def run(self):
        case = self.bridge.case
        sequence = self.bridge._next_sequence()
        request = case / 'lua-bridge.private.request'
        temporary = request.with_suffix('.tmp')
        temporary.write_bytes(REQUEST.pack(b'S7LB', 1, sequence, len(self.code)) + self.code)
        response = case / f'lua-bridge-{sequence}.private.response'
        self.sent = time.perf_counter()
        os.replace(temporary, request)
        deadline = self.sent + 10
        while not response.exists():
            if time.perf_counter() > deadline:
                return
            time.sleep(0.0005)
        self.answered = time.perf_counter()
        for _ in range(100):
            try:
                response.unlink()
                break
            except PermissionError:
                time.sleep(0.002)
        request.unlink(missing_ok=True)


def measure(case, trials=40, size=96, settle=(0.6, 1.0), points=((22000, 87000), (34000, 87000)), alpha=0.8, seed=7,
            source='lua', keep_focus=False):
    bridge = Bridge(case)
    rng = random.Random(seed)
    for attempt in range(5):
        try:
            # The bridge can still hold its answer file open for a moment.
            bridge.run(f'focalizer.setLookAt({points[0][0]}, {points[0][1]}) focalizer.alpha={alpha}')
            break
        except PermissionError:
            time.sleep(0.2)
    time.sleep(1.5)
    region = Region(*client_centre(size), size)
    window = game_window()
    rows = []
    try:
        # Noise floor of an unmoved camera (animated water, units, particles).
        noise, previous, until = 0.0, region.grab(), time.perf_counter() + 1.0
        while time.perf_counter() < until:
            current = region.grab()
            noise = max(noise, difference(current, previous))
            previous = current
            time.sleep(0.002)
        threshold = max(6.0, 3.0 * noise)
        for trial in range(trials):
            if keep_focus and user32.GetForegroundWindow() != window:
                focus(window)
                time.sleep(0.5)
            target = points[(trial + 1) % 2]
            reference = region.grab()
            if source == 'key':
                chunk = KeyScroll(0x27 if trial % 2 == 0 else 0x25)  # VK_RIGHT / VK_LEFT
            else:
                chunk = Chunk(bridge, f'focalizer.setLookAt({target[0]}, {target[1]}) focalizer.alpha={alpha}')
            chunk.start()
            changed = None
            limit = time.perf_counter() + 3.0
            while time.perf_counter() < limit:
                stamp = time.perf_counter()
                if difference(region.grab(), reference) > threshold:
                    changed = stamp
                    break
            # Keep sampling the transition; the settled view is taken after the pause below.
            samples = []
            if changed is not None:
                until = changed + 0.8
                while time.perf_counter() < until:
                    stamp = time.perf_counter()
                    samples.append((stamp, sample(region.grab())))
            chunk.join(10)
            # An unfocused client runs its own background throttling: such trials are reported, not counted.
            row = dict(trial=trial, bridge_ms=None, latency_ms=None, foreground=user32.GetForegroundWindow() == window)
            if chunk.sent is not None and changed is not None:
                row['latency_ms'] = round((changed - chunk.sent) * 1000, 2)
            if chunk.answered is not None:
                row['bridge_ms'] = round((chunk.answered - chunk.sent) * 1000, 2)
            time.sleep(rng.uniform(*settle))
            if samples and chunk.sent is not None:
                final = sample(region.grab())
                arrival = None
                for stamp, value in reversed(samples):
                    if sample_difference(value, final) > threshold:
                        break
                    arrival = stamp
                if arrival is not None:
                    row['arrival_ms'] = round((arrival - chunk.sent) * 1000, 2)
            rows.append(row)
    finally:
        region.close()
    values = [r['latency_ms'] for r in rows if r['latency_ms'] is not None and r['foreground']]
    summary = dict(input=source, trials=trials, valid=len(values), foreground=sum(r['foreground'] for r in rows),
                   threshold=round(threshold, 2), noise=round(noise, 2))
    if values:
        ordered = sorted(values)
        summary.update(median_ms=round(statistics.median(values), 2), mean_ms=round(statistics.fmean(values), 2),
                       p10_ms=ordered[len(ordered) // 10], p90_ms=ordered[(len(ordered) * 9) // 10],
                       min_ms=ordered[0], max_ms=ordered[-1])
    arrivals = sorted(r['arrival_ms'] for r in rows if r.get('arrival_ms') is not None and r['foreground'])
    if arrivals:
        summary.update(arrival_valid=len(arrivals), arrival_median_ms=round(statistics.median(arrivals), 2),
                       arrival_p10_ms=arrivals[len(arrivals) // 10], arrival_p90_ms=arrivals[(len(arrivals) * 9) // 10])
    try:
        live = json.loads((case / 'on12-spatial-live.private.json').read_text())
        summary.update(fg_state=live.get('fg_state'), fg_provider=live.get('fg_provider'), fg_mode=live.get('fg_mode'))
    except (OSError, ValueError):
        pass
    return dict(format='s7-camera-latency-v1', summary=summary, trials=rows)


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('case', type=Path)
    p.add_argument('--trials', type=int, default=40)
    p.add_argument('--input', choices=('lua', 'key'), default='lua', help='camera jump through the Lua bridge, or arrow-key scrolling')
    p.add_argument('--keep-focus', action='store_true', help='bring the game to the foreground before every trial')
    p.add_argument('--output', type=Path)
    args = p.parse_args()
    report = measure(args.case, args.trials, source=args.input, keep_focus=args.keep_focus)
    text = json.dumps(report, indent=2)
    if args.output:
        args.output.write_text(text, encoding='utf-8')
    print(json.dumps(report['summary']))


if __name__ == '__main__':
    main()
