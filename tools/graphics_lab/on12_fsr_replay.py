"""Pack recorded game frames for native/on12_fsr_replay_gpu.cpp.

    python tools/graphics_lab/on12_fsr_replay.py --case <capture> --sequence 3 --output frames.bin [--frames 1]

The planes are what the preparation pass hands to the upscaler: device depth,
motion in render pixels (from the camera where no object wrote its own) and
the reactive mask.
"""
import argparse
import json
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'native'))
import remaster_replay as replay  # noqa: E402

MAGIC = 0x52534658


def device_depth(normalized, meta):
    """Depth as the preparation pass writes it (on12_reconstruction_depth.h)."""
    m = np.array(meta['camera'], np.float64).reshape(4, 4)
    a = (m[:3, 2] @ m[:3, 3]) / (m[:3, 3] @ m[:3, 3])
    b = m[3, 2] - a * m[3, 3]
    with np.errstate(divide='ignore', invalid='ignore'):
        z = a + b / (normalized * meta['depth_scale'])
    valid = np.isfinite(z) & (normalized > 0) & (normalized < 1) & (z >= -1e-5) & (z <= 1.00001)
    return np.where(valid, np.clip(z, 0, 1), 0. if b > 0 else 1.).astype(np.float32), valid


def motion(distance, valid, meta, before):
    """Position in the frame before minus position now, in pixels without jitter."""
    h, w = distance.shape
    result = np.zeros((h, w, 2), np.float32)
    if before is None:
        return result
    eye, right, up, forward, ray = replay.camera(meta, w, h)
    y, x = np.mgrid[0:h, 0:w].astype(np.float64)
    point = eye + ((ray[0] * x + ray[2])[..., None] * right + (ray[1] * y + ray[3])[..., None] * up + forward) * distance[..., None]
    clip = np.concatenate([point, np.ones((h, w, 1))], -1) @ np.array(before['camera'], float).reshape(4, 4)
    with np.errstate(divide='ignore', invalid='ignore'):
        px, py = (clip[..., 0] / clip[..., 3] + 1) * w / 2, (1 - clip[..., 1] / clip[..., 3]) * h / 2
    moved = np.stack([px - (x - meta['jitter'][0]), py - (y - meta['jitter'][1])], -1)
    good = valid & (clip[..., 3] > 0) & np.isfinite(moved).all(-1) & (np.abs(moved) < (w, h)).all(-1)
    result[good] = moved[good]
    return result


def pack(case, sequences, count):
    numbers = [(sequence, number) for sequence in sequences for number in sorted(
        int(f.name.split('-')[4].split('.')[0]) for f in case.glob(f'on12-scene-frame-{sequence}-*.private.json'))[:count]]
    if not numbers:
        raise ValueError(f'No frames for {sequences}.')
    parts, before, size = [], None, None
    for sequence, number in numbers:
        name = lambda kind, end='bin', sequence=sequence, number=number: case / f'on12-{kind}-{sequence}-{number}.private.{end}'
        meta = json.loads(name('scene-frame', 'json').read_text())
        normalized = replay.plane(name('scene-depth'))[..., 0]
        colour = replay.plane(name('scene-current-source'))
        colour = (colour[..., [2, 1, 0]] / 255.).astype(np.float16)
        mask = replay.plane(name('reactive-mask'))[..., 0] if name('reactive-mask').exists() else np.zeros(normalized.shape, np.float32)
        depth, valid = device_depth(normalized.astype(np.float64), meta)
        vectors = motion(normalized.astype(np.float64) * meta['depth_scale'], valid, meta, before)
        geometry = name('geometry-motion')
        if geometry.exists() and before is not None:
            own = replay.plane(geometry)
            use = valid & np.isfinite(own).all(-1) & (own[..., 2] > 0) & (own[..., 3] == 1)
            vectors[use] = own[use][:, :2]
        reactive = np.where(valid, np.clip(np.nan_to_num(mask.astype(np.float32), nan=1.), 0, 1), 1.)
        planes = [np.dstack([colour, np.ones(colour.shape[:2], np.float16)]), depth, vectors.astype(np.float16), np.round(reactive * 255).astype(np.uint8)]
        size = planes[1].shape
        parts.append(struct.pack('<16f4f', *meta['camera'], meta['depth_scale'], *meta['jitter'], 16.667) + b''.join(p.tobytes() for p in planes))
        before = meta
    return struct.pack('<4I', MAGIC, size[1], size[0], len(parts)) + b''.join(parts)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('--case', type=Path, required=True)
    p.add_argument('--sequence', type=int, required=True, action='append', help='repeat for several bursts of one still view')
    p.add_argument('--frames', type=int, default=1)
    p.add_argument('--output', type=Path, required=True)
    args = p.parse_args()
    args.output.write_bytes(pack(args.case, args.sequence, args.frames))


if __name__ == '__main__':
    main()
