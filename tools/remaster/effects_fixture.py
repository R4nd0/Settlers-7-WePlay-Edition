r"""Build and run the effects fixture (docs/REMASTER-EFFECTS.md).

    python tools/remaster/lease.py run --holder E1 -- python tools/remaster/effects_fixture.py \
        --archive <Gfx.bba> --runtime <product On12 folder> --output work/effects/fixture-01

Draws an own picture with the player's original effect programs and the replacements on
the product's D3D9On12 runtime. The output holds compiled game programs: private.
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture
import fixture_card
import effects
import foliage_fixture
import materials
import materials_fixture

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]


def vertex(listing):
    # Splashes and rings cut themselves away where this value is negative, as it is in all four corners.
    return foliage_fixture.vertex(listing).replace('o.v1 = float4(sin(at.x * 2.3 + 1)', 'o.v1 = float4(.7')


# One flame of the game's fire: c0 place and size in the picture, c1 number of the picture, next one, blend, turn.
FLAME = '''float4 c0 : register(c0); float4 c1 : register(c1);
struct Out { float4 at : POSITION; float4 colour : COLOR0; float4 uv : TEXCOORD0; float4 more : TEXCOORD1; float3 seen : TEXCOORD2; float3 fog : TEXCOORD3; };
float2 Cell(float n, float2 corner) { return (float2(fmod(n, 8), floor(n / 8)) + float2(.02, .01) + float2(.96, .98) * corner) * float2(.125, .5); }
Out Main(float2 at : POSITION)
{
    Out o; float2 corner = float2(at.x * .5 + .5, .5 - at.y * .5), turned = float2(at.x * cos(c1.w) - at.y * sin(c1.w), at.x * sin(c1.w) + at.y * cos(c1.w));
    o.at = float4(c0.xy + turned * c0.zw, .5, 1); o.colour = float4(.875, .65, .585, 1);
    o.uv = float4(Cell(c1.x, corner), Cell(c1.y, corner)); o.more = float4(0, 0, c1.z, 1); o.seen = 1; o.fog = 0;
    return o;
}'''


def fire(archive, compiler, output):
    """The game's own fire, private like the programs: 256 by 128, sixteen flames."""
    import io
    import numpy as np
    from PIL import Image
    import assets_inventory
    source = assets_inventory.Source(archive)
    try:
        image = np.asarray(Image.open(io.BytesIO(source.read('Particles/Fire1.dds'))).convert('RGBA'))
    finally:
        source.close()
    (output / 'fire.bin').write_bytes(image[..., [2, 1, 0, 3]].tobytes())
    (output / 'fire.own').write_bytes(compiler(FLAME, 'Main', 'vs_3_0'))


def prepare(archive, output):
    output.mkdir(parents=True)
    samples, compiler = {}, materials.Compiler()
    raw, _ = effects.build(archive, samples=samples)
    (output / 'effects.bin').write_bytes(raw)
    (output / 'noise.bin').write_bytes(materials_fixture.picture())
    for n, (vs, ps) in enumerate(samples.values()):
        for suffix, data in (('vs', vs), ('ps', ps), ('own', compiler(vertex(compiler.listing(ps)), 'Main', 'vs_3_0'))):
            (output / f'{n}.{suffix}').write_bytes(data)
    fire(archive.with_name('Shr.bba'), compiler, output)
    (output / 'list.txt').write_text('\n'.join(samples) + '\n')
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', f'/I{ROOT / "native"}', str(HERE / 'effects_fixture.cpp'), f'/Fe:{output / "effects_fixture.exe"}',
                    f'/Fo:{output / "effects_fixture.obj"}', '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--archive', type=Path, required=True)
    parser.add_argument('--runtime', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    fixture_card.option(parser)
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('Use a folder below work/.')
    if not (output / 'effects_fixture.exe').exists():
        prepare(args.archive, output)
    result = subprocess.run([str(output / 'effects_fixture.exe'), str(args.runtime.resolve()) if args.runtime else '-', str(output)], env=fixture_card.environment(args.card, output / 'effects_fixture.exe'), capture_output=True, text=True, timeout=600)
    (output / 'result.txt').write_text(result.stdout)
    print(f'exit {result.returncode}\n{result.stdout}{result.stderr}')
    return result.returncode


if __name__ == '__main__':
    sys.exit(main())
