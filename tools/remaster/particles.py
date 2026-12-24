r"""Particle programs of the remaster, built on the player's PC (docs/REMASTER-PARTICLES.md).

    python tools/remaster/particles.py build --archive <Gfx.bba> --output work/particles/build-01

Compiles native/remaster_particles.hlsl (own code only) with the Windows
compiler and names the vertex/pixel pairs of the game it replaces by SHA-256,
read from the player's own archive. particles.bin has the file layout of
materials.bin. The archive stays unchanged.
"""
import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
import materials  # noqa: E402

SOURCE = ROOT / 'native/remaster_particles.hlsl'
# The game's soft particles; those without scene depth (interface, glow) stay original.
# Low shader quality hands over another fog and stays original too.
RECORDS, QUALITIES = {'SoftParticleShader': 'Particle'}, ('High', 'Medium')
SAMPLERS, CONSTANTS = {0, 1}, {0, 6, 8, 72, 74}


def programs(text=None):
    text = SOURCE.read_text('ascii') if text is None else text
    compiler, result = materials.Compiler(), {}
    from tools.graphics_lab import on12_motion_assets as assets
    for entry in RECORDS.values():
        code = assets.executable(compiler(text, entry))
        used = materials.inspect(compiler.listing(code))
        if not set(used['samplers']) <= SAMPLERS or not set(used['constants']) <= CONSTANTS:
            raise ValueError(f'{entry} uses more than the game has bound.')
        result[entry] = code, used
    return result


def build(archive, text=None, samples=None):
    """(particles.bin, report); samples collects record -> (vertex, pixel) of the game, private."""
    from tools.graphics_lab import on12_motion_assets as assets, on12_motion_scene as scene, on12_reactive_sources as sources
    import assets_inventory
    source, made, pairs = assets_inventory.Source(archive), programs(text), {}
    key = lambda code: hashlib.sha256(assets.executable(code)).digest()
    order = list(made)
    try:
        for vendor in materials.FLAVORS:
            for quality in QUALITIES:
                family = scene.Family(source.archive, f'Graphics/Shaders/Particle_{vendor}_{quality}.ShaderLib', source.read)
                for record, entry in RECORDS.items():
                    vertex, original = sources.vertex(family, record), family.pixel(record).code
                    if not scene.compatible(vertex, original) or not scene.compatible(vertex, made[entry][0]):
                        raise ValueError(f'{record} has another interface.')
                    pairs[key(vertex), key(original)] = order.index(entry), 1
                    if samples is not None:
                        samples[record] = vertex, original
    finally:
        source.close()
    raw = materials.pack(pairs, [made[name][0] for name in order])
    return raw, dict(pairs=len(pairs), sha256=hashlib.sha256(raw).hexdigest(), programs={n: dict(bytes=len(c), instructions=u['instructions'], samplers=u['samplers']) for n, (c, u) in made.items()})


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
    (args.output / 'particles.bin').write_bytes(raw)
    (args.output / 'particles.json').write_text(json.dumps(report, indent=1))
    print(json.dumps(report, indent=1))
    return 0


if __name__ == '__main__':
    sys.exit(main())
