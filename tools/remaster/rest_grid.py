r"""Standing grid in a still view: does an upscaled picture carry the raster of its scaling?

    python tools/remaster/rest_grid.py <bench folder> [--scenes town forest units] [--period 3]

Compares the still images of a bench result: A is the reference (FSR 4.1), B the
candidate. A flicker figure cannot see this fault, because the pattern stands
still. 1080p from 720p repeats its sample positions every 3 output pixels, 1080p
from 540p every 2. Per tile of 48 x 48 pixels the amplitude at that period (in
grey levels) counts as far as it rises above its neighbour frequencies, across and down; a tile
fails when it exceeds the reference tile by more than LIMIT. Exit code 1: a tile fails.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np

TILE, LIMIT = 48, 2


def grid(grey, period=3):
    """Grey levels of the pattern with this period, per tile (rows, columns)."""
    if TILE % period:
        raise ValueError(f'The period must divide {TILE}.')
    rows, columns = (n // TILE for n in grey.shape)
    tiles = grey[:rows * TILE, :columns * TILE].astype(np.float64).reshape(rows, TILE, columns, TILE).swapaxes(1, 2)
    window = np.hanning(TILE + 1)[:TILE]  # an edge that runs through the tile must not count as a pattern
    tiles = (tiles - tiles.mean((2, 3), keepdims=True)) * np.outer(window, window)
    spectrum = np.abs(np.fft.fft2(tiles)) * 2 / window.sum() ** 2
    k = TILE // period
    # The window spreads a peak over its direct neighbours, so the surroundings start at 3.
    around = [(y, x) for y in range(-4, 5) for x in range(-4, 5) if max(abs(y), abs(x)) >= 3]
    # The raster repeats across and down. Bands, steps and beams of the game do so in one direction only.
    return np.min([np.maximum(spectrum[:, :, y % TILE, x % TILE] - np.median([spectrum[:, :, (y + dy) % TILE, (x + dx) % TILE] for dy, dx in around], 0), 0)
                   for y, x in ((k, 0), (0, k))], 0)


def compare(reference, candidate, period=3):
    """Figures of both pictures (luma) and the tiles in which the candidate shows more grid."""
    a, b = grid(reference, period), grid(candidate, period)
    excess = b - a
    order = np.argsort(-excess, axis=None)[:5]
    worst = [dict(x=int(n % a.shape[1]) * TILE, y=int(n // a.shape[1]) * TILE, reference=round(float(a.flat[n]), 2), candidate=round(float(b.flat[n]), 2)) for n in order]
    return dict(reference_mean=float(a.mean()), candidate_mean=float(b.mean()), reference_max=float(a.max()), candidate_max=float(b.max()),
                excess_max=float(excess.max()), failed_tiles=int((excess > LIMIT).sum()), tiles=int(a.size), worst=worst)


def load(path):
    from PIL import Image
    return np.asarray(Image.open(path).convert('RGB'), np.float64) @ [.2126, .7152, .0722]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('folder', type=Path)
    parser.add_argument('--scenes', nargs='+')
    parser.add_argument('--period', type=int, choices=(2, 3), default=3)
    args = parser.parse_args(argv)
    images = args.folder / 'images'
    scenes = args.scenes or sorted(p.name[:-len('-still-a.png')] for p in images.glob('*-still-a.png'))
    if not scenes:
        parser.error('No still images in this folder.')
    result = {scene: compare(*(load(images / f'{scene}-still-{role}.png') for role in 'ab'), args.period) for scene in scenes}
    print(json.dumps(result, indent=1))
    return int(any(scene['failed_tiles'] for scene in result.values()))


if __name__ == '__main__':
    sys.exit(main())
