r"""Effect programs of the remaster, built on the player's PC (docs/REMASTER-EFFECTS.md).

    python tools/remaster/effects.py build --archive <Gfx.bba> --output work/effects/build-01

Appends native/remaster_fx.hlsl to the shader source in the player's own archive and
compiles one program per effect program of the game. effects.bin has the format of
materials.bin and contains programs of the game: never commit or ship it.
"""
import argparse
import hashlib
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import materials

SOURCE, SKY = ROOT / 'native/remaster_fx.hlsl', ROOT / 'native/remaster_fx_sky.hlsl'
CONSTANTS = range(192, 196)
PARTICLE, FULLSCREEN = 1, 2  # groups: the class reads the state of the draw for a particle, not for the rest
# part: (library, source, group, {program of the game: replacement}); a library with {} exists per vendor
PARTS = {
    'FX_PARTICLE': ('Particle_{}_High', 'Particles.inc', PARTICLE, {'PSParticleMain': 'FxParticlePlain', 'PSSoftParticleMain': 'FxParticleSoft'}),
    'FX_SKY': ('Sky_{}_High', 'Sky.inc', FULLSCREEN, {'PSCloudCoverMain': 'FxSkyCover', 'PSCloudCopyMain': 'FxSkyCopy'}),
    'FX_RAIN': ('Rain_{}_High', 'Rain.inc', FULLSCREEN, {'PSRainConeMain': 'FxRainCone', 'PSRainDropsMain': 'FxRainDrops', 'PSRainRingsMain': 'FxRainRings'}),
    'FX_LIGHTNING': ('Lightning', None, FULLSCREEN, {'PSLightningMain': 'FxBolt', 'PSLightningPostMain': 'FxBoltGlow', 'PSCloudPostMain': 'FxCloudFlash'}),
}


def embedded(data):
    """Shader source inside a library that has no .inc of its own."""
    return re.search(rb'SOURCECODE=\$(\w+)\{(.*?)\}\$\1', data, re.S)[2].decode('latin1')


def build(archive, own=None, samples=None):
    """(effects.bin, report); samples collects one original pair per program."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    own = SOURCE.read_text('ascii') + '\n#ifdef FX_SKY\n' + SKY.read_text('ascii') + '\n#endif\n' if own is None else own
    source, compiler = assets_inventory.Source(archive), materials.Compiler()
    read = lambda name: source.read('Graphics/Shaders/' + name).decode('latin1')
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    pairs, programs, report = {}, [], {}
    variants = lambda library: materials.FLAVORS.items() if '{}' in library else [('', '')]

    def whole_text(part, vendor, define):
        library, include, *_ = PARTS[part]
        text = materials.flatten(include, read) if include else embedded(source.read(f'Graphics/Shaders/{library.format(vendor)}.ShaderLib'))
        text = re.sub(r'(?m)^[ \t]*#include[ \t]+"([\w.]+)"[^\n]*', lambda m: materials.flatten(m[1], read), text)
        return (f'#define {define}\n#define HIGH\n' if define else '') + text + f'\n#define {part}\n' + own
    try:
        for part, (library, _, _, wanted) in PARTS.items():
            compiler.expect(whole_text(part, *next(iter(variants(library)))), dict.fromkeys(wanted.values()))
        for part, (library, include, group, wanted) in PARTS.items():
            for vendor, define in variants(library):
                resource = f'Graphics/Shaders/{library.format(vendor)}.ShaderLib'
                family, made, whole = scene.Family(source.archive, resource, source.read), {}, whole_text(part, vendor, define)
                for record in family.records:
                    name = re.search(r'ps_function\s*=\s*"(\w+)"', family.body(record)[2].decode('latin1'))
                    if not name or name[1] not in wanted:
                        continue
                    name, original = name[1], family.pixel(record).code
                    if name not in made:
                        code = assets.executable(compiler(whole, wanted[name]))
                        old, new = materials.inspect(compiler.listing(original)), materials.inspect(compiler.listing(code))
                        if (not set(new['samplers']) <= set(old['samplers']) or not set(new['constants']) <= {*old['constants'], *CONSTANTS}
                                or not set(new['inputs']) <= set(old['inputs']) or max(old['constants'], default=0) >= CONSTANTS[0]):
                            raise ValueError(f'{name} needs more than the original offers.')
                        if code not in programs:
                            programs.append(code)
                        made[name] = programs.index(code)
                        report.setdefault(name, dict(instructions=[old['instructions'], new['instructions']], pairs=0))
                    vertex = sources.vertex(family, record)
                    if not scene.compatible(vertex, original) or not scene.compatible(vertex, programs[made[name]]):
                        raise ValueError(f'{name}: shader pair does not fit.')
                    if samples is not None:
                        samples.setdefault(name, (vertex, original))
                    entry = made[name], group
                    known = pairs.setdefault((key(vertex), key(original)), entry)
                    if programs[known[0]] != programs[entry[0]]:
                        raise ValueError('One original pair has two replacements.')
                    report[name]['pairs'] += known is entry
        if set(report) != {name for *_, wanted in PARTS.values() for name in wanted}:
            raise ValueError('An effect program is missing.')
    finally:
        source.close()
    raw = materials.pack(pairs, programs)
    materials.unpack(raw)
    return raw, dict(pairs=len(pairs), programs=len(programs), bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest(), details=report)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['build'])
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents or args.output.exists():
        parser.error('Use a fresh output below work/.')
    raw, report = build(args.archive)
    args.output.mkdir(parents=True)
    (args.output / 'effects.bin').write_bytes(raw)
    (args.output / 'effects.private.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
