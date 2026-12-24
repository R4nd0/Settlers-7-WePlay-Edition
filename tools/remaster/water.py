r"""Water programs of the remaster, built on the player's PC (docs/REMASTER-WATER.md).

    python tools/remaster/water.py build --archive <Gfx.bba> --output work/water/build-01

Compiles native/remaster_water.hlsl (own code only) with the Windows compiler
and names the vertex/pixel pairs of the game it replaces by SHA-256, read from
the player's own archive. water.bin has the file layout of materials.bin,
water-detail.bin the one of rock.bin. The archive stays unchanged.
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import materials  # noqa: E402

SOURCE = ROOT / 'native/remaster_water.hlsl'
# record of the game: (entry, switch group); low shader quality has no scene depth and stays original.
RECORDS = {'RiverColor': ('River', 1), 'BorderColor': ('Border', 1)}
QUALITIES = ('High', 'Medium')
SAMPLERS, CONSTANTS = {0, 1, 4, 7, 13, 14}, {*range(218, 224)}


def programs(text=None):
    text = SOURCE.read_text('ascii') if text is None else text
    compiler, result = materials.Compiler(), {}
    from tools.graphics_lab import on12_motion_assets as assets
    for entry, _ in RECORDS.values():
        code = assets.executable(compiler(text, entry))
        used = materials.inspect(compiler.listing(code))
        if not set(used['samplers']) <= SAMPLERS or any(c > 107 and c not in CONSTANTS for c in used['constants']):
            raise ValueError(f'{entry} uses more than the host offers.')
        result[entry] = code, used
    return result


def build(archive, text=None, samples=None):
    """(water.bin, report); samples collects record -> (vertex, pixel) of the game, private."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    source, made, pairs = assets_inventory.Source(archive), programs(text), {}
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    order = list(made)
    try:
        for vendor in materials.FLAVORS:
            for quality in QUALITIES:
                family = scene.Family(source.archive, f'Graphics/Shaders/Water_{vendor}_{quality}.ShaderLib', source.read)
                for record, (entry, group) in RECORDS.items():
                    vertex, original = sources.vertex(family, record), family.pixel(record).code
                    if not scene.compatible(vertex, original) or not scene.compatible(vertex, made[entry][0]):
                        raise ValueError(f'{record} has another interface.')
                    pairs[key(vertex), key(original)] = order.index(entry), group
                    if samples is not None:
                        samples[f'{record}-{vendor}_{quality}'] = vertex, original
    finally:
        source.close()
    raw = materials.pack(pairs, [made[name][0] for name in order])
    return raw, dict(pairs=len(pairs), sha256=hashlib.sha256(raw).hexdigest(), programs={n: dict(bytes=len(c), instructions=u['instructions'], samplers=u['samplers']) for n, (c, u) in made.items()})


def field(size, seed, low, high, power, wind=None):
    """Periodic random surface with wave numbers low..high: (height, d/dx, d/dy), unit slope."""
    import numpy as np
    rng = np.random.default_rng(seed)
    k = np.fft.fftfreq(size, 1 / size)
    kx, ky = np.meshgrid(k, k)
    length = np.hypot(kx, ky)
    amount = np.where((length >= low) & (length <= high), np.maximum(length, 1) ** -power, 0)
    if wind is not None:
        amount = amount * (.25 + np.abs(kx * np.cos(wind) + ky * np.sin(wind)) / np.maximum(length, 1)) ** 2
    wave = np.fft.fft2(rng.normal(size=(size, size))) * amount
    height, dx, dy = (np.fft.ifft2(w).real for w in (wave, wave * 1j * kx, wave * 1j * ky))
    scale = 1 / np.sqrt((dx ** 2 + dy ** 2).mean() / 2)
    return height / height.std(), dx * scale, dy * scale


def even(value):
    """The same picture with every brightness equally frequent (0..1)."""
    import numpy as np
    order = value.ravel().argsort().argsort()
    return order.reshape(value.shape) / (value.size - 1)


def detail(size=512, seed=11):
    """The one own texture: xy wave slope, z foam, w light net."""
    import numpy as np
    _, dx, dy = field(size, seed, 2, 40, 2.1, wind=.6)
    _, crack = materials.facets(size, 15, seed + 1)
    _, big = materials.facets(size, 6, seed + 2)
    cloud = field(size, seed + 3, 2, 14, 1.2)[0]
    grain = field(size, seed + 4, 20, 120, .6)[0]
    foam = even(-np.minimum(crack, .5) * 2.2 - np.minimum(big, .6) * 1.2 + cloud * .5 + grain * .28)
    _, net = materials.facets(size, 9, seed + 5)
    net = np.exp(-(net / .1) ** 1.2) * .75 + np.exp(-net / .3) * .25
    return np.clip(np.rint(np.stack([.5 + np.tanh(dx / 2.6) * .5, .5 + np.tanh(dy / 2.6) * .5, foam, net], -1) * 255), 0, 255).astype(np.uint8)


def texture():
    image = detail()
    levels = image.shape[0].bit_length()
    return struct.pack('<8s2I', b'S7ROCK01', image.shape[0], levels) + materials.chain(image), image


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('build')
    one.add_argument('--archive', type=Path, required=True)
    one.add_argument('--output', type=Path, required=True)
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    raw, report = build(args.archive)
    args.output.mkdir(parents=True)
    (args.output / 'water.bin').write_bytes(raw)
    (args.output / 'water-detail.bin').write_bytes(texture()[0])
    (args.output / 'water.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
