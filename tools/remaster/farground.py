r"""Far ground programs of the remaster, built on the player's PC (docs/REMASTER-FARGROUND.md).

    python tools/remaster/farground.py build --archive <Gfx.bba> --output work/farground/build-01

Puts native/remaster_farground.hlsl between the helpers and the programs of the terrain
source in the player's own archive and compiles the base ground, its distant form, the
slope layers and the map edge, each in a full and a light form. farground.bin has the format
of materials.bin and contains programs of the game: never commit or ship it. The own
texture (`texture`) holds no game data.
"""
import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import materials

SOURCE = ROOT / 'native/remaster_farground.hlsl'
GROUP, SAMPLER, CONSTANTS, FOG = 1, 11, [186, 187, *range(196, 200), 203], 22  # c22: fog colour of the map, set for the whole pass
PICTURE = {'PS_MainZero': 2, 'PSMainBase': 4}  # groups: colour picture of the whole map, of a part that follows the camera. The class shows it to the roads
SIZE = 512
BASE = 'FarSurface(i.m_TexCoord.xy, i.m_ShadowCoord.w);'
SLOPE = 'FarSurface(i.m_TexCoord0.xy, i.m_ShadowCoord.w);'
# These two read the colour picture of the whole map, which has the same edge as the normals.
WHOLE = ' i.m_TexCoord.zw = FarInside(i.m_TexCoord.zw);'
# program of the game: (input structure, preparation). The map edge has no distance; it is always far away.
# PSCliffBumpLayerMain stays original: the slope layer next to the camera, and it has no map normal.
TILE = ' i.m_TexCoord.zw = FarInsideTile(i.m_TexCoord.zw, i.m_TexCoord.xy);'
PROGRAMS = {'PSMainBase': ('PSBaseIn', BASE + TILE), 'PS_MainZero': ('PSZeroIn', BASE + WHOLE), 'PSBorderMain': ('PSBorderIn', 'FarSurface(i.m_TexCoord.xy, 1e6f);' + WHOLE),
            **{f'PSCliff{n}Main': (f'PSCliff{n}In', SLOPE) for n in ('Layer', 'LowLayer')}}


def compose(text, define, own, light):
    """Player's helpers, own functions, player's programs, own entries."""
    source = materials.compose(text, define, own, {name: (kind, GROUP, prepare) for name, (kind, prepare) in PROGRAMS.items()}, 'FARGROUND')
    edge = 'return PSBorderMain(i);'
    if edge not in source:
        raise ValueError('The map edge has no entry.')
    source = source.replace(edge, 'return FarMist(PSBorderMain(i), i.m_TexCoord.xy);')
    return ('#define FAR_LIGHT\n' if light else '') + source


def build(archive, own=None, samples=None):
    """(farground.bin, report); samples collects one original pair and its input structure per program.

    Program n of the first half is the full form, n + half the light form of the same pair."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = SOURCE.read_text('ascii') if own is None else own
    source, compiler = assets_inventory.Source(archive), materials.Compiler()
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    pairs, forms, report = {}, [], {}
    try:
        text = materials.flatten('Terrain.inc', read)
        for vendor, define in materials.FLAVORS.items():
            family = scene.Family(source.archive, f'Graphics/Shaders/Terrain_{vendor}_High.ShaderLib', source.read)
            whole, made = [compose(text, define, own, light) for light in (False, True)], {}
            for record in family.records:
                name = re.search(r'ps_function\s*=\s*"(\w+)"', family.body(record)[2].decode('latin1'))
                if not name or name[1] not in PROGRAMS:
                    continue
                name, original = name[1], family.pixel(record).code
                old = materials.inspect(compiler.listing(original))
                if name not in made:
                    form = tuple(assets.executable(compiler(one, 'Remaster_' + name)) for one in whole)
                    for code in form:
                        new = materials.inspect(compiler.listing(code))
                        if (not set(new['samplers']) <= {*old['samplers'], SAMPLER} or not set(new['constants']) <= {*old['constants'], *CONSTANTS, FOG}
                                or not set(new['inputs']) <= set(old['inputs']) or max(old['samplers']) >= SAMPLER or max(old['constants']) >= min(CONSTANTS)):
                            raise ValueError(f'{name} needs more than the original offers.')
                        report.setdefault(name, dict(instructions=[old['instructions']], pairs=0))['instructions'].append(new['instructions'])
                    if form not in forms:
                        forms.append(form)
                    made[name] = forms.index(form)
                vertex = sources.vertex(family, record)
                if not scene.compatible(vertex, original) or not all(scene.compatible(vertex, code) for code in forms[made[name]]):
                    raise ValueError(f'{name}: shader pair does not fit.')
                if samples is not None and name not in samples:
                    fields = re.search(r'struct\s+' + PROGRAMS[name][0] + r'\s*\{(.*?)\}', text, re.S)[1]
                    samples[name] = vertex, original, re.findall(r'(float\d?)\s+(\w+)\s*:\s*(\w+)', re.sub('//.*', '', fields))
                known = pairs.setdefault((key(vertex), key(original)), (made[name], PICTURE.get(name, GROUP)))
                if known[0] != made[name]:
                    raise ValueError('One original pair has two replacements.')
                report[name]['pairs'] += known[0] == made[name]
        if set(report) != set(PROGRAMS):
            raise ValueError('A ground program is missing.')
    finally:
        source.close()
    programs = [form[light] for light in (0, 1) for form in forms]
    raw = materials.pack(pairs, programs)
    materials.unpack(raw)
    return raw, dict(pairs=len(pairs), programs=len(programs), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), details=report)


def land(size=SIZE, seed=41):
    """The own texture, 128 m repeat: uneven ground, its tone, wide patches. Noise only: no form that the eye could find again."""
    import numpy as np
    noise = materials.noise
    height = sum(noise(size, c, seed + n) * a for n, (c, a) in enumerate(((5, 1.), (9, .8), (17, .5), (34, .28), (67, .14), (131, .07))))
    patch = sum(noise(size, c, seed + 20 + n) * a for n, (c, a) in enumerate(((3, 1.), (6, .7), (13, .45), (29, .25))))
    tone = sum(noise(size, c, seed + 30 + n) * a for n, (c, a) in enumerate(((21, .5), (43, .5), (85, .45), (171, .4)))) + patch * .25
    out = materials.relief(height, tone, .6, 1)
    unit = np.tanh(patch / patch.std() * .8) * .45
    out[..., 3] = np.clip(np.rint((unit - unit.mean() + .5) * 255), 0, 255)
    return out


def texture():
    image = land()
    return struct.pack('<8s2I', b'S7ROCK01', SIZE, SIZE.bit_length()) + materials.chain(image, .3)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['build', 'texture'])
    parser.add_argument('--archive', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    if args.command == 'texture':
        from PIL import Image
        args.output.mkdir(parents=True)
        (args.output / 'farground-land.bin').write_bytes(texture())
        for n, name in enumerate(('slope-x', 'slope-y', 'tone', 'patches')):
            Image.fromarray(land()[..., n]).save(args.output / f'{name}.png')
        return 0
    if not args.archive:
        parser.error('build needs --archive.')
    raw, report = build(args.archive)
    args.output.mkdir(parents=True)
    (args.output / 'farground.bin').write_bytes(raw)
    (args.output / 'farground.private.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
