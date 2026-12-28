r"""Water programs of the remaster, built on the player's PC (docs/REMASTER-WATER.md).

    python tools/remaster/water.py build --archive <Gfx.bba> --output work/water/build-01

Compiles native/remaster_water.hlsl (own code only) and, for falling water, basins and lava,
native/remaster_water_scene.hlsl behind the shader source of the player's own archive.
water.bin therefore holds programs of the game: never commit or ship it. It names the vertex/pixel pairs of the game it replaces by SHA-256, read from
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

SOURCE, SCENE = ROOT / 'native/remaster_water.hlsl', ROOT / 'native/remaster_water_scene.hlsl'
# record of the game: (entry, switch group); low shader quality has no scene depth and stays original.
RECORDS = {'RiverColor': ('River', 1), 'BorderColor': ('Border', 1)}
QUALITIES = ('High', 'Medium')
SAMPLERS, CONSTANTS = {0, 1, 4, 5, 7, 13, 14, 15}, {*range(218, 224)}
# The additions, switched apart: {record: (library, qualities, entry)}. Group 1 is the water as it was; group
# CALM and STRONG replace it, one row per pair each, while the additions are on. The ocean of medium quality
# draws a flat plane without scene depth: the same program, the host lends it the distance.
CALM, STRONG, SEA, DEPTH, FALL, RAIN = 2, 3, 16, 32, 64, 128  # RAIN: the cone of rain, only watched; DEPTH: the host lends the scene distance at s0; FALL: the host reads where the water lands; SEA: a flag, the host reads the level and colour of the ocean at this draw
MORE = {**{record: ('Water', QUALITIES, entry) for record, (entry, _) in RECORDS.items()}, 'OceanWater': ('Water', QUALITIES, 'Ocean')}
SCENES = {'WaterfallShader': ('Entity', QUALITIES, 'Falls'), 'WaterfallInstancingShader': ('Entity', QUALITIES, 'Falls'),
          'WaterShader': ('Entity', QUALITIES, 'Basin'), 'WaterInstancingShader': ('Entity', QUALITIES, 'Basin'), 'Lava': ('Water', QUALITIES, 'Lava')}
MORE_CONSTANTS = CONSTANTS | {180, 181, 182, *range(160, 176)}
RAIN_CONSTANT = 33  # pixel constant, a threshold: 1 = no rain
LIMITS = 128, 32  # pairs and programs the host accepts


def programs(text=None):
    """{name: (code, use)}: River, Border and the additions of own code, 'Ocean-2' calm and 'Ocean-3' strong."""
    text = SOURCE.read_text('ascii') if text is None else text
    compiler, result = materials.Compiler(), {}
    from tools.graphics_lab import on12_motion_assets as assets
    wanted = [(entry, entry, '', CONSTANTS) for entry, _ in RECORDS.values()]
    for level in (CALM, STRONG):
        for entry in dict.fromkeys(entry for _, _, entry in MORE.values()):
            define = '#define MORE 1\n' + '#define STRONG 1\n' * (level == STRONG) + '#define OCEAN 1\n' * (entry == 'Ocean')
            wanted.append((f'{entry}-{level}', entry, define, MORE_CONSTANTS))
    for _, entry, define, _ in wanted:
        compiler.expect(define + text, [entry])
    for name, entry, define, constants in wanted:
        code = assets.executable(compiler(define + text, entry))
        used = materials.inspect(compiler.listing(code))
        if not set(used['samplers']) <= SAMPLERS or any(c > 107 and c not in constants for c in used['constants']):
            raise ValueError(f'{name} uses more than the host offers.')
        result[name] = code, used
    return result


def scene_text(source, vendor, quality, entry, level, own):
    library = next(row[0] for row in SCENES.values() if row[2] == entry)
    game = materials.flatten(library + '.inc', lambda name: source.read('Graphics/Shaders/' + name).decode('latin1'))
    head = f'#define {materials.FLAVORS[vendor]}\n#define {quality.upper()}\n#define {entry.upper()} 1\n#define STRONG {int(level == STRONG)}\n'
    return head + game + '\n' + own


def composed(source, vendor, quality, entry, level, original, compiler, own):
    """Falling water, basins and lava: own entry behind the player's source, with the inputs and constants of the original."""
    from tools.graphics_lab import on12_motion_assets as assets
    code = assets.executable(compiler(scene_text(source, vendor, quality, entry, level, own), entry))
    old, new = materials.inspect(compiler.listing(original)), materials.inspect(compiler.listing(code))
    extra = {180, 218, 219, 220, 221, 223} if entry == 'Lava' else {0, 6, 180} if entry == 'Basin' else {0, 3, 6, 180, *range(160, 176)}
    # The game keeps the camera in c0 and the colour of the sun in c6 for all pixel programs of the scene.
    if (not set(new['samplers']) <= {*old['samplers'], 13, *((14,) if entry == 'Lava' else (4,) if entry == 'Falls' else ())} or not set(new['constants']) <= {*old['constants'], *extra}
            or not set(new['inputs']) <= {*old['inputs'], *('dcl_texcoord3' if entry == 'Basin' else 'dcl_texcoord',)}):  # handed over by the vertex programs
        raise ValueError(f'{entry} needs more than the original offers.')
    return code, new


def pack(rows, codes):
    """The layout of materials.bin; a pair may have one row per group."""
    rows = sorted(rows)
    if (not rows or len(rows) > LIMITS[0] or not 0 < len(codes) <= LIMITS[1] or len({(v, p, g) for v, p, g, _ in rows}) != len(rows)
            or any(not 0 <= n < len(codes) or g & ~(SEA | DEPTH | FALL | RAIN) not in (1, CALM, STRONG) for _, _, g, n in rows)):
        raise ValueError('Invalid water table.')
    body, at, table = b''.join(materials.PAIR.pack(v, p, n, g) for v, p, g, n in rows), 0, b''
    for code in codes:
        table += materials.PROGRAM.pack(at, len(code), hashlib.sha256(code).digest())
        at += len(code)
    body += table + b''.join(codes)
    return materials.HEADER.pack(materials.MAGIC, 1, len(rows), len(codes), len(body), hashlib.sha256(body).digest()) + body


def build(archive, text=None, samples=None, own=None):
    """(water.bin, report); samples collects record -> (vertex, pixel) of the game, private."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = SCENE.read_text('ascii') if own is None else own
    source, compiler = assets_inventory.Source(archive), materials.Compiler()
    try:
        for entry in dict.fromkeys(row[2] for row in SCENES.values()):
            for quality in QUALITIES:
                for level in (CALM, STRONG):
                    compiler.expect(scene_text(source, next(iter(materials.FLAVORS)), quality, entry, level, own), [entry])
        made, rows, codes, more = programs(text), {}, [], {}
    except BaseException:
        source.close()
        raise
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()

    def row(vertex, original, group, code):
        if not scene.compatible(vertex, code):
            raise ValueError('A replacement does not fit the vertex program of the game.')
        if code not in codes:
            codes.append(code)
        at = key(vertex), key(original), group
        if codes[rows.setdefault(at, codes.index(code))] != code:
            raise ValueError('One original pair has two replacements.')

    try:
        for vendor in materials.FLAVORS:
            for quality in QUALITIES:
                family = scene.Family(source.archive, f'Graphics/Shaders/Water_{vendor}_{quality}.ShaderLib', source.read)
                for record, (entry, group) in RECORDS.items():
                    vertex, original = sources.vertex(family, record), family.pixel(record).code
                    if not scene.compatible(vertex, original):
                        raise ValueError(f'{record} has another interface.')
                    row(vertex, original, group, made[entry][0])
                    if samples is not None:
                        samples[f'{record}-{vendor}_{quality}'] = vertex, original
            for record, (library, qualities, entry) in {**MORE, **SCENES}.items():
                for quality in qualities:
                    family = scene.Family(source.archive, f'Graphics/Shaders/{library}_{vendor}_{quality}.ShaderLib', source.read)
                    vertex, original = sources.vertex(family, record), family.pixel(record).code
                    if not scene.compatible(vertex, original):
                        raise ValueError(f'{record} has another interface.')
                    for level in (CALM, STRONG):
                        name = f'{entry}-{level}'
                        if record not in MORE and (vendor, quality, name) not in more:
                            more[vendor, quality, name] = made[name] = composed(source, vendor, quality, entry, level, original, compiler, own)
                        row(vertex, original, level | SEA * (entry == 'Ocean') | DEPTH * (entry == 'Ocean' and quality == 'Medium') | FALL * (entry == 'Falls'), (made[name] if record in MORE else more[vendor, quality, name])[0])
                    if samples is not None:
                        samples[f'{record}-{vendor}_{quality}'] = vertex, original
            family = scene.Family(source.archive, f'Graphics/Shaders/Rain_{vendor}_High.ShaderLib', source.read)
            for record in family.records:
                if b'"PSRainConeMain"' not in family.body(record)[2]:
                    continue
                vertex, original = sources.vertex(family, record), family.pixel(record).code
                if RAIN_CONSTANT not in materials.inspect(compiler.listing(original))['constants']:
                    raise ValueError('The rain keeps its strength elsewhere.')
                for level in (CALM, STRONG):
                    rows.setdefault((key(vertex), key(original), level | RAIN), 0)
                if samples is not None:
                    samples[f'Rain-{vendor}_High'] = vertex, original
        if not any(g & RAIN for *_, g in rows):
            raise ValueError('The rain program is missing.')
    finally:
        source.close()
    raw = pack([(*at, n) for at, n in rows.items()], codes)
    return raw, dict(pairs=len(rows), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), programs={n: dict(bytes=len(c), instructions=u['instructions'], samplers=u['samplers']) for n, (c, u) in made.items()})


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
