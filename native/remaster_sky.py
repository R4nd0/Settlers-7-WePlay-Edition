"""Do the remaster passes leave sky and backlit mountains readable? Check on recorded frames.

    python native/remaster_sky.py --build work/<build> --case <capture> --output work/<fresh> --sun X Y Z --frames 37:3071 44:3471

Sky is what has no depth, at least 12 pixels away from anything that has. Against "off", per look:

new_edges_percent  sky pixels whose brightness step is 3 grey levels larger than any step of "off"
                   within 2 pixels, and more than twice as large (steps are measured over 2 pixels)
sky_detail         cloud structure (deviation from the mean of 129 pixels) that is kept, 1 = all
clipped_points     additional share of sky pixels with a channel at 254 or above, in points
dark_detail        structure (17 pixels) that is kept on surfaces of brightness below 70 beyond 400 m

The limits were set before the first result of the version they were made for. Changes with time are
not seen here: a still picture cannot show what the rest hold of the host does at a switch.
"""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

import remaster_replay as replay

NEW_EDGES, SKY_DETAIL, CLIPPED, DARK_DETAIL = .02, .85, 1.0, .6


def box(v, size):
    """Mean over size x size pixels, borders repeated."""
    r = size // 2
    for axis in (0, 1):
        pad = [(0, 0), (0, 0)]
        pad[axis] = (r + 1, r)
        s = np.cumsum(np.pad(v, pad, 'edge'), axis)
        v = (np.take(s, range(size, s.shape[axis]), axis) - np.take(s, range(0, s.shape[axis] - size), axis)) / size
    return v


def largest(v, r):
    out = v.copy()
    for axis in (0, 1):
        out = np.max([np.roll(out, n, axis) for n in range(-r, r + 1)], 0)
    return out


def step(v):
    return np.hypot(np.roll(v, -1, 0) - np.roll(v, 1, 0), np.roll(v, -1, 1) - np.roll(v, 1, 1))


def kept(before, after, size, where, weight):
    """Slope of the local structure of `after` over that of `before`."""
    share = np.maximum(box(weight, size), 1e-6)
    a, b = (np.where(where, v - box(v * weight, size) / share, 0)[where] for v in (before, after))
    return float((a * b).sum() / max((a * a).sum(), 1e-6))


def compare(before, after, distance):
    grey = [v.astype(float) @ (.2126, .7152, .0722) for v in (before, after)]
    open_sky = distance >= 1e6
    sky = box(open_sky.astype(float), 25) > .9999
    sky[:3] = sky[-3:] = sky[:, :3] = sky[:, -3:] = False
    old, new = largest(step(grey[0]), 2), step(grey[1])
    clip = [float((v[sky] >= 254).any(-1).mean() * 100) for v in (before, after)]
    dark = (distance < 1e6) & (distance > 40000) & (box(grey[0], 17) < 70)
    solid = (~open_sky).astype(float)
    return dict(new_edges_percent=round(float(((new > old + 3) & (new > 2 * old))[sky].mean() * 100), 3),
                sky_detail=round(kept(*grey, 129, sky, open_sky.astype(float)), 3), clipped_points=round(clip[1] - clip[0], 2),
                dark_detail=round(kept(*grey, 17, dark, solid), 3), sky_pixels=int(sky.sum()), dark_pixels=int(dark.sum()),
                dark_mean=[round(float(v[dark].mean()), 1) for v in grey])


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', type=Path, help='leave out to compare pictures already in --output')
    p.add_argument('--case', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--sun', type=float, nargs=3)
    p.add_argument('--frames', nargs='+', required=True, metavar='SEQUENCE:FRAME')
    p.add_argument('--looks', nargs='+', default=['subtle', 'default', 'strong'])
    p.add_argument('--mode', default='batch', choices=('batch', 'batch-warp'))
    args = p.parse_args()
    frames = [tuple(map(int, f.split(':'))) for f in args.frames]
    if args.build:
        replay.batch(args.build / 'remaster_gpu.exe', [(args.case, s, n, f'{s}-{n}') for s, n in frames], ','.join(f'{k}:{k}:all:0' for k in args.looks), args.output, args.sun, args.mode)
    report, failed = {}, False
    for s, n in frames:
        name = lambda kind, end='bin': args.case / f'on12-{kind}-{s}-{n}.private.{end}'
        scale = json.loads(name('scene-frame', 'json').read_text())['depth_scale']
        before, distance = replay.plane(name('scene-current-source'))[..., 2::-1], replay.plane(name('scene-depth'))[..., 0].astype(float) * scale
        for look in args.looks:
            row = compare(before, np.asarray(Image.open(args.output / f'{s}-{n}-{look}.png').convert('RGB')), distance)
            # "strong" is meant to change more; only its edges have a limit.
            row['passed'] = row['new_edges_percent'] <= NEW_EDGES and (look == 'strong' or (row['sky_detail'] >= SKY_DETAIL and row['clipped_points'] <= CLIPPED and row['dark_detail'] >= DARK_DETAIL))
            failed |= not row['passed']
            report[f'{s}-{n} {look}'] = row
    print(json.dumps(report, indent=1))
    return int(failed)


if __name__ == '__main__':
    raise SystemExit(main())
