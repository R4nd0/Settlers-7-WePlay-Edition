"""Prepare recorded scenes for remaster_gpu.exe and turn its output into images.

    python native/remaster_replay.py replay --build work/<build> --case <folder> --sequence 3 --frame 6541 --output work/<fresh> [--sun X Y Z | --estimate-sun]
    python tools/remaster/lease.py run --holder <name> -- python native/remaster_replay.py time ... --size 1707 960

Recorded scenes hold no sun direction. --estimate-sun fits one to the picture
(diffuse light and screen-space shadows); it is a stand-in for the uploaded
constant and must be reported as an estimate.
"""
import argparse
import json
import struct
import subprocess
from pathlib import Path

import numpy as np
from PIL import Image


def plane(path):
    raw = path.read_bytes()
    size, version, width, height, _, _, kind = struct.unpack_from('<4IQ2I', raw)
    if size != 32 or version != 1:
        raise ValueError(f'Unknown capture {path.name}')
    data = np.frombuffer(raw, np.uint8 if kind in (21, 22) else np.float32, offset=32)
    return data.reshape(height, width, -1)


def camera(meta, width, height):
    """Eye, right, up, forward and the slopes per pixel (as BuildFrameConstants)."""
    m = np.array(meta['camera'], float).reshape(4, 4)
    forward = m[:3, 3] / np.linalg.norm(m[:3, 3])
    axes, slope, offset = [], [], []
    for a in (0, 1):
        o = m[:3, a] @ forward
        v = m[:3, a] - o * forward
        slope.append(np.linalg.norm(v)); axes.append(v / slope[-1]); offset.append(o)
    eye = np.linalg.solve(m[:3, [0, 1, 3]].T, -m[3, [0, 1, 3]])
    jx, jy = meta['jitter']
    ray = (2 / width / slope[0], -2 / height / slope[1], (-1 - offset[0] - 2 * jx / width) / slope[0], (1 - offset[1] + 2 * jy / height) / slope[1])
    return eye, axes[0], axes[1], forward, ray


def estimate_sun(colour, distance, meta, step=4):
    h, w = distance.shape
    eye, right, up, forward, ray = camera(meta, w, h)
    ys, xs = np.mgrid[2:h - 2:step, 2:w - 2:step]
    point = lambda x, y: np.stack([(ray[0] * x + ray[2]), (ray[1] * y + ray[3]), np.ones(x.shape)], -1) * distance[y, x][..., None]
    basis = np.stack([right, up, forward])
    p = point(xs, ys)
    n = np.cross(point(xs, ys - 2) - point(xs, ys + 2), point(xs + 2, ys) - point(xs - 2, ys))
    n /= np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
    n *= np.where((n * p).sum(-1, keepdims=True) > 0, -1, 1)
    light = (colour[ys, xs, 2::-1] / 255.) ** 2.2
    luminance = light @ (.2126, .7152, .0722)
    # Flat, near surfaces only: silhouettes have no usable normal.
    curve = np.abs(distance[ys, xs - 2] + distance[ys, xs + 2] + distance[ys - 2, xs] + distance[ys + 2, xs] - 4 * distance[ys, xs]) / distance[ys, xs]
    use = (distance[ys, xs] < 25000) & (curve < .004) & (luminance > .005) & (luminance < .9)
    p, n, value = p[use], n[use] @ basis, np.log(luminance[use])
    best = []
    for elevation in range(15, 80, 5):
        for azimuth in range(0, 360, 10):
            e, a = np.radians([elevation, azimuth])
            sun = np.array([np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)])
            view = basis @ sun
            lit = np.maximum(n @ sun, 0)
            shadow = np.zeros(len(p), bool)
            for t in np.geomspace(60, 2500, 14):
                q = p + n @ basis.T * 15 + view * t
                x = np.round((q[:, 0] / q[:, 2] - ray[2]) / ray[0]).astype(int); y = np.round((q[:, 1] / q[:, 2] - ray[3]) / ray[1]).astype(int)
                inside = (x >= 0) & (y >= 0) & (x < w) & (y < h) & (q[:, 2] > 100)
                behind = q[:, 2] - distance[np.clip(y, 0, h - 1), np.clip(x, 0, w - 1)]
                shadow |= inside & (behind > 20) & (behind < 900)
            best.append((np.corrcoef(lit * ~shadow, value)[0, 1], elevation, azimuth, sun))
    best.sort(key=lambda r: -r[0])
    return best


def picture(path):
    raw = path.read_bytes()
    width, height = struct.unpack_from('<2I', raw)
    return Image.fromarray(np.frombuffer(raw, np.uint8, offset=8).reshape(height, width, 3))


PASSES = ('ambient_occlusion', 'contact_shadow', 'bounce_light', 'aerial_perspective', 'light_shafts', 'bloom', 'local_contrast', 'grading', 'sun_and_shade', 'valley_fog', 'indirect_light', 'sun_contact', 'cloud_shadows', 'far_shadows', 'foot_shade')
VIEWS = dict(occlusion=('ambient_occlusion', 1), contact=('contact_shadow', 2), normals=('ambient_occlusion', 3), haze=('aerial_perspective', 4),
             shafts=('light_shafts', 5), bounce=('bounce_light', 6), crowns=('ambient_occlusion', 7), indirect=('indirect_light', 11), indirect_occlusion=('indirect_light', 12), sun_contact=('sun_contact', 13), clouds=('cloud_shadows', 14), far_shadows=('far_shadows', 15), foot=('foot_shade', 16))


def configurations(text):
    """all = every single pass, the three looks and the diagnostic views; else label:look:passes:view,..."""
    if text == 'looks':
        return 'subtle:subtle:all:0,default:default:all:0,strong:strong:all:0'
    if text != 'all':
        return text
    single = [f'{name}:default:{name}:0' for name in PASSES]
    return ','.join([configurations('looks'), *single, *(f'view-{name}:default:{p}:{v}' for name, (p, v) in VIEWS.items())])


def with_mask(source, mask, target):
    """The game's shadow result (0 = sunlit) as alpha of the colour, as the host sends it. Older captures have none."""
    if not mask.exists():
        return source
    raw, shadow = bytearray(source.read_bytes()), plane(mask)
    np.frombuffer(raw, np.uint8, offset=32).reshape(shadow.shape)[..., 3] = 255 - shadow[..., 2]
    target.write_bytes(raw)
    return target


def batch(executable, frames, configs, output, sun, mode='batch', keep_raw=False, light=None):
    """frames: (case folder, capture sequence, frame number, image prefix). Writes PNGs, or raw RGB8 with keep_raw.
    light: the live report of the capture (sun_diffuse, ambient_0..5) instead of the values of save 69."""
    output.mkdir(parents=True, exist_ok=True)
    lines = []
    for case, sequence, frame, prefix in frames:
        name = lambda kind, end='bin': case / f'on12-{kind}-{sequence}-{frame}.private.{end}'
        meta, text = json.loads(name('scene-frame', 'json').read_text()), output / f'{prefix}.txt'
        text.write_text(' '.join(map(repr, [meta['depth_scale'], *meta['jitter'], *meta['camera']])) + (' 1 ' + ' '.join(map(repr, sun)) if sun else ' 0')
                        + ((' 1' if name('sun-mask').exists() else ' 0' if light else '') + (''.join(f' {v!r}' for k in ('sun_diffuse', *(f'ambient_{n}' for n in range(6))) for v in light[k][:3]) if light and sun else '')))
        reactive = name('reactive-mask')
        lines.append('\t'.join(map(str, (text, with_mask(name('scene-current-source'), name('sun-mask'), output / f'{prefix}-colour.bin'), name('scene-depth'), reactive if reactive.exists() else '-', output / prefix, frame))))
    (output / 'list.txt').write_text('\n'.join(lines) + '\n')
    done = subprocess.run([str(executable), mode, configs, str(output / 'list.txt')], capture_output=True, text=True, timeout=1800)
    if done.returncode:
        raise SystemExit(done.stderr or done.stdout)
    if not keep_raw:
        for raw in output.glob('*.rgb8'):
            picture(raw).save(raw.with_suffix('.png'))
            raw.unlink()
    return json.loads(done.stdout)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('mode', choices=('replay', 'replay-warp', 'time', 'time-stages'))
    p.add_argument('--build', type=Path, required=True)
    p.add_argument('--case', type=Path, required=True)
    p.add_argument('--sequence', type=int, required=True)
    p.add_argument('--frame', type=int, required=True)
    p.add_argument('--output', type=Path, required=True, help='fresh folder below work/')
    p.add_argument('--sun', type=float, nargs=3)
    p.add_argument('--estimate-sun', action='store_true')
    p.add_argument('--configs', default='all', help='all, looks, or label:look:passes:view,...')
    p.add_argument('--size', type=int, nargs=2, action='append', help='render size(s) for time')
    p.add_argument('--frames', type=int, default=600)
    args = p.parse_args()
    name = lambda kind, end='bin': args.case / f'on12-{kind}-{args.sequence}-{args.frame}.private.{end}'
    meta = json.loads(name('scene-frame', 'json').read_text())
    source, depth, reactive = name('scene-current-source'), name('scene-depth'), name('reactive-mask')
    args.output.mkdir(parents=True)
    sun, report = args.sun, dict(sun='given' if args.sun else None)
    if args.estimate_sun:
        ranked = estimate_sun(plane(source), plane(depth)[..., 0].astype(float) * meta['depth_scale'], meta)
        sun = ranked[0][3].tolist()
        report.update(sun='estimated from the picture', candidates=[dict(correlation=round(float(c), 3), elevation=e, azimuth=a) for c, e, a, _ in ranked[:6]])
    executable = args.build / 'remaster_gpu.exe'
    if not args.mode.startswith('time'):
        report['runs'] = [batch(executable, [(args.case, args.sequence, args.frame, 'image')], configurations(args.configs), args.output, sun,
                                'batch-warp' if args.mode.endswith('warp') else 'batch')]
        Image.fromarray(plane(source)[..., 2::-1].copy()).save(args.output / 'image-off.png')
    else:
        text, mask = args.output / 'frame.txt', name('sun-mask')
        text.write_text(' '.join(map(repr, [meta['depth_scale'], *meta['jitter'], *meta['camera']])) + (' 1 ' + ' '.join(map(repr, sun)) if sun else ' 0') + (' 1' if mask.exists() else ''))
        source = with_mask(source, mask, args.output / 'colour.bin')
        report['runs'] = []
        for width, height in args.size or [(1707, 960)]:
            done = subprocess.run([str(executable), args.mode, str(text), str(source), str(depth), str(reactive) if reactive.exists() else '-',
                                   str(width), str(height), str(args.frames)], capture_output=True, text=True, timeout=600)
            if done.returncode:
                raise SystemExit(done.stderr or done.stdout)
            report['runs'].append(json.loads(done.stdout))
    (args.output / 'report.json').write_text(json.dumps(report, indent=2))
    print(json.dumps(report))


if __name__ == '__main__':
    main()
