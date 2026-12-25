"""Do the remaster passes leave open terrain alone? Colour guard on recorded frames.

    python native/remaster_tone.py --build work/<build> --case <capture> --output work/<fresh> --sun X Y Z --frames 2:1291 30:2731

Open terrain is found from depth alone: 48 pixel blocks that lie on a plane (90 % of
the pixels within 60 cm, so grass cards belong to it), face up, and whose eight
neighbours do so too: no wall, tree or rock nearby. Blue, grey and white blocks (water, stone,
snow) are left out. Haze is meant to change the distance, so only blocks nearer
than the start of the haze count.

Limits in CIELAB: mean lightness within 1.0 and hue within 2 degrees per frame. On a meadow
(chroma about 40) both together are a difference of 1.7, below the 2.3 usually given as just
noticeable. No more than 5 % of the pixels may be dark specks: they lose a tenth of their lightness while
most of the 5x5 pixels around them do not. Connected shade (a house's shadow on the road) is what the
sun pass is for; it is reported as shaded_percent.
"""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

import remaster_replay as replay

LIGHTNESS, HUE, SPECKS, BLOCK = 1.0, 2.0, 5.0, 48


def lab(rgb):
    v = rgb.astype(np.float64) / 255
    v = np.where(v <= .04045, v / 12.92, ((v + .055) / 1.055) ** 2.4)
    v = v @ np.array([[.4124, .3576, .1805], [.2126, .7152, .0722], [.0193, .1192, .9505]]).T / [.9505, 1, 1.089]
    f = np.where(v > .008856, np.cbrt(v), 7.787 * v + 16 / 116)
    return np.stack([116 * f[..., 1] - 16, 500 * (f[..., 0] - f[..., 1]), 200 * (f[..., 1] - f[..., 2])], -1)


def open_terrain(meta, distance, colour):
    """Boolean per block."""
    h, w = distance.shape
    eye, right, up, forward, ray = replay.camera(meta, w, h)
    y, x = np.mgrid[0:h, 0:w]
    way = (ray[0] * x + ray[2])[..., None] * right + (ray[1] * y + ray[3])[..., None] * up + forward
    point, rows, cols = eye + way * distance[..., None], h // BLOCK, w // BLOCK
    flat = np.zeros((rows, cols), bool)
    # Ground level 40 m and start 1.8 times the viewing distance as in remaster_effects.
    limit = max(eye[2] - 4000, 2000) / max(-forward[2], .35) * 1.8
    for r in range(rows):
        for c in range(cols):
            at = slice(r * BLOCK, (r + 1) * BLOCK, 3), slice(c * BLOCK, (c + 1) * BLOCK, 3)
            if distance[at].max() > limit:
                continue
            q = point[at].reshape(-1, 3)
            a = np.c_[q[:, :2] - q[:, :2].mean(0), np.ones(len(q))]
            plane = np.linalg.lstsq(a, q[:, 2], rcond=None)[0]
            flat[r, c] = np.percentile(np.abs(q[:, 2] - a @ plane), 90) < 60 and np.hypot(*plane[:2]) < .75
    pad = np.pad(flat, 1, constant_values=True)
    alone = np.all([pad[1 + i:rows + 1 + i, 1 + j:cols + 1 + j] for i in (-1, 0, 1) for j in (-1, 0, 1)], 0)
    means = colour[:rows * BLOCK, :cols * BLOCK].reshape(rows, BLOCK, cols, BLOCK, 3).mean((1, 3))
    return alone & (np.hypot(means[..., 1], means[..., 2]) > 18) & (means[..., 2] > 0)


def specks(before, after):
    """(dark pixels, those of them that stand alone)."""
    dark = after[..., 0] < before[..., 0] * .9
    pad = np.pad(dark, 2, mode='edge').astype(np.uint8)
    h, w = dark.shape
    near = sum(pad[i:h + i, j:w + j] for i in range(5) for j in range(5))
    return dark, dark & (near <= 13)


def compare(before, after, blocks):
    where = np.zeros(before.shape[:2], bool)
    where[:blocks.shape[0] * BLOCK, :blocks.shape[1] * BLOCK] = blocks.repeat(BLOCK, 0).repeat(BLOCK, 1)
    dark, alone = specks(before, after)
    a, b = before[where], after[where]
    hue = lambda v: np.degrees(np.arctan2(v[:, 2].mean(), v[:, 1].mean()))
    return dict(lightness=round(float(b[:, 0].mean() - a[:, 0].mean()), 2), hue=round(float(hue(b) - hue(a)), 2),
                chroma=round(float(np.hypot(b[:, 1], b[:, 2]).mean() - np.hypot(a[:, 1], a[:, 2]).mean()), 2),
                shaded_percent=round(float(dark[where].mean() * 100), 2), specks_percent=round(float(alone[where].mean() * 100), 2))


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--build', type=Path, help='leave out to compare pictures already in --output')
    p.add_argument('--case', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--sun', type=float, nargs=3)
    p.add_argument('--frames', nargs='+', required=True, metavar='SEQUENCE:FRAME')
    p.add_argument('--look', default='default')
    p.add_argument('--mode', default='batch', choices=('batch', 'batch-warp'))
    args = p.parse_args()
    frames = [tuple(map(int, f.split(':'))) for f in args.frames]
    if args.build:
        # A cloud darkens open ground on purpose, by at most a quarter of the sun; everything else must not.
        passes = '+'.join(p for p in replay.PASSES if p != 'cloud_shadows')
        replay.batch(args.build / 'remaster_gpu.exe', [(args.case, s, n, f'{s}-{n}') for s, n in frames], f'{args.look}:{args.look}:{passes}:0', args.output, args.sun, args.mode)
    report, failed = {}, False
    for s, n in frames:
        name = lambda kind, end='bin': args.case / f'on12-{kind}-{s}-{n}.private.{end}'
        meta = json.loads(name('scene-frame', 'json').read_text())
        before = lab(replay.plane(name('scene-current-source'))[..., 2::-1])
        blocks = open_terrain(meta, replay.plane(name('scene-depth'))[..., 0].astype(np.float64) * meta['depth_scale'], before)
        if blocks.sum() < 5:
            report[f'{s}-{n}'] = dict(blocks=int(blocks.sum()), result='too little open terrain')
            continue
        row = compare(before, lab(np.asarray(Image.open(args.output / f'{s}-{n}-{args.look}.png').convert('RGB'))), blocks)
        row.update(blocks=int(blocks.sum()), passed=abs(row['lightness']) <= LIGHTNESS and abs(row['hue']) <= HUE and row['specks_percent'] <= SPECKS)
        failed |= not row['passed']
        report[f'{s}-{n}'] = row
    print(json.dumps(report, indent=1))
    raise SystemExit(failed)


if __name__ == '__main__':
    main()
