"""Does a remaster pass add flicker? Measured on recorded consecutive frames.

    python native/remaster_flicker.py --build work/<build> --case <capture> --output work/<fresh> --sun X Y Z --bursts 2 3 4 [--mode batch]

Moving view: frame n is moved to frame n+1 with depth and camera, then the
change of what the pass ADDED is measured, in grey levels of 255. The same
number for the untouched picture tells how much change is there anyway;
`picture_mean` is the change of the finished picture.
Still view: the frames are accumulated like a temporal upscaler does (90 %
history, jitter removed) and pixels are counted whose brightness goes up and
down by 3 levels or more. This stands in for FSR; it is not FSR.
The product holds the jitter while the camera rests, so a still burst can be one
repeated picture. The report counts jitter phases and moved steps; one phase only
proves that a pass adds nothing by itself.
"""
import argparse
import json
from pathlib import Path

import numpy as np

import remaster_replay as replay

LUMA = np.array([.299, .587, .114], np.float32)


def image(path):
    raw = path.read_bytes()
    width, height = np.frombuffer(raw, np.uint32, 2)
    return np.frombuffer(raw, np.uint8, offset=8).reshape(height, width, 3).astype(np.float32) @ LUMA


def bilinear(a, x, y):
    h, w = a.shape
    x, y = np.clip(x, 0, w - 1.001), np.clip(y, 0, h - 1.001)
    i, j = x.astype(np.int32), y.astype(np.int32)
    u, v = (x - i).astype(np.float32), (y - j).astype(np.float32)
    return (a[j, i] * (1 - u) + a[j, i + 1] * u) * (1 - v) + (a[j + 1, i] * (1 - u) + a[j + 1, i + 1] * u) * v


class Frame:
    def __init__(self, case, sequence, number):
        name = lambda kind, end='bin': case / f'on12-{kind}-{sequence}-{number}.private.{end}'
        self.meta = json.loads(name('scene-frame', 'json').read_text())
        self.distance = replay.plane(name('scene-depth'))[..., 0].astype(np.float64) * self.meta['depth_scale']
        self.colour = replay.plane(name('scene-current-source'))[..., 2::-1].astype(np.float32) @ LUMA
        mask = name('reactive-mask')
        self.blended = replay.plane(mask)[..., 0] > .55 if mask.exists() else np.zeros(self.distance.shape, bool)  # .5 also marks solid objects


def move(now, before):
    """Pixel positions of this frame's surfaces in the frame before, and where they are the same surface."""
    h, w = now.distance.shape
    eye, right, up, forward, ray = replay.camera(now.meta, w, h)
    y, x = np.mgrid[0:h, 0:w]
    d = now.distance[..., None]
    point = eye + ((ray[0] * x + ray[2])[..., None] * right + (ray[1] * y + ray[3])[..., None] * up + forward) * d
    clip = np.concatenate([point, np.ones((h, w, 1))], -1) @ np.array(before.meta['camera'], float).reshape(4, 4)
    jitter = before.meta['jitter']
    px = (clip[..., 0] / clip[..., 3] + 1) * w / 2 + jitter[0]
    py = (1 - clip[..., 1] / clip[..., 3]) * h / 2 + jitter[1]
    inside = (px > 1) & (py > 1) & (px < w - 2) & (py < h - 2)
    ix, iy = np.clip(np.round(px).astype(int), 0, w - 1), np.clip(np.round(py).astype(int), 0, h - 1)
    same = np.abs(before.distance[iy, ix] / clip[..., 3] - 1) < .01
    return px, py, inside & same & ~now.blended & ~before.blended[iy, ix]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--case', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--sun', type=float, nargs=3, required=True)
    p.add_argument('--bursts', type=int, nargs='+', required=True)
    p.add_argument('--still', action='store_true', help='all bursts show one unmoved view')
    p.add_argument('--look', default='default')
    p.add_argument('--configs', help='label:look:passes,... instead of every single pass')
    p.add_argument('--mode', default='batch-keep', choices=('batch', 'batch-warp', 'batch-keep'))
    args = p.parse_args()
    numbers = [(s, sorted(int(f.name.split('-')[4].split('.')[0]) for f in args.case.glob(f'on12-scene-frame-{s}-*.private.json'))) for s in args.bursts]
    labels = [*replay.PASSES, 'all']
    configs = ','.join(f'{n}:{args.look}:{n}:0' for n in labels)
    if args.configs:
        labels = [c.split(':')[0] for c in args.configs.split(',')]
        configs = ','.join(f'{c}:0' for c in args.configs.split(','))
    names = [(args.case, s, n, f'{s}-{n}') for s, frames in numbers for n in frames]
    replay.batch(args.build / 'remaster_gpu.exe', names, configs, args.output, args.sun, args.mode, keep_raw=True)
    load = lambda label, s, n: image(args.output / f'{s}-{n}-{label}.rgb8')
    result = {}
    if args.still:
        for label in ['off', *labels]:
            history, values = None, []
            for s, frames in numbers:
                for n in frames:
                    f = Frame(args.case, s, n)
                    y, x = np.mgrid[0:f.colour.shape[0], 0:f.colour.shape[1]]
                    now = bilinear(f.colour if label == 'off' else load(label, s, n), x + f.meta['jitter'][0], y + f.meta['jitter'][1])
                    history = now if history is None else history * .9 + now * .1
                    values.append(history)
                    solid = ~f.blended if len(values) == 1 else solid & ~f.blended
            v = np.stack(values[8:])
            step = np.diff(v, axis=0)
            rise, fall = np.maximum(step, 0).sum(0), np.maximum(-step, 0).sum(0)
            result[label] = dict(flicker_percent=round(float(((np.minimum(rise, fall) >= 3) & solid).sum() / solid.sum() * 100), 4),
                                 mean_step=round(float(np.abs(step)[:, solid].mean()), 4))
    else:
        rows, whole = {label: [] for label in ['off', *labels]}, {label: [] for label in labels}
        for s, frames in numbers:
            loaded = {n: Frame(args.case, s, n) for n in frames}
            for a, b in zip(frames, frames[1:]):
                x, y, good = move(loaded[b], loaded[a])
                change = lambda now, before: np.abs(now - bilinear(before, x, y))[good]
                rows['off'].append(change(loaded[b].colour, loaded[a].colour))
                for label in labels:
                    now, before = load(label, s, b), load(label, s, a)
                    rows[label].append(change(now - loaded[b].colour, before - loaded[a].colour))
                    whole[label].append(change(now, before).mean())
        for label, parts in rows.items():
            v = np.concatenate(parts)
            result[label] = dict(mean=round(float(v.mean()), 3), p99=round(float(np.percentile(v, 99)), 2), over_8_percent=round(float((v > 8).mean() * 100), 3))
            if label in whole:
                result[label]['picture_mean'] = round(float(np.mean(whole[label])), 3)
    for raw in args.output.glob('*.rgb8'):
        raw.unlink()
    metas = [json.loads((args.case / f'on12-scene-frame-{s}-{n}.private.json').read_text()) for _, s, n, _ in names]
    moved = sum(a['sequence'] == b['sequence'] and a['camera'] != b['camera'] for a, b in zip(metas, metas[1:]))
    if not args.still and moved < len(names) - len(numbers):
        raise SystemExit(f'camera moved in {moved} of {len(names) - len(numbers)} steps only; not a moving view')
    report = dict(jitter_phases=len({tuple(m['jitter']) for m in metas}), moved_steps=moved, view='still' if args.still else 'moving', frames=len(names), bursts=len(numbers), look=args.look, result=result)
    (args.output / 'flicker.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report))


if __name__ == '__main__':
    main()
