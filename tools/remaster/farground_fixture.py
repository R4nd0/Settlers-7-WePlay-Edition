r"""Build and run the far ground fixture (docs/REMASTER-FARGROUND.md).

    python tools/remaster/lease.py run --holder H1 -- python tools/remaster/farground_fixture.py \
        --archive <Gfx.bba> --runtime <product On12 folder> --output work/farground/fixture-01

Draws an own picture with the player's original ground programs and the replacements on
the product's D3D9On12 runtime. The output holds compiled game programs: private.
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture
import fixture_card
import farground
import materials
import materials_fixture

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]


PLACE = 'float4(.4 + m / 900, .3 + m / 40)'  # on the whole map, on the colour map
WHOLE = '(at * .5 + .5).xyxy'                 # exactly one map: its edges are the edges of the picture
PART = '((at * .5 + .5) * .875).xyxy'         # the same for a map that takes 7/8 of its textures


def vertex(fields, place=PLACE):
    """Own vertex program for the inputs of a ground program: 2.3 by 1.3 km of map, distance 400 m."""
    values = {**materials_fixture.VALUES, 'm_TexCoord': place, 'm_TexCoord0': place, 'm_ShadowCoord': 'float4(screen.xy * 40000, 1, 40000)'}
    body = ' '.join(f'o.{name} = ({values[name]}).{materials_fixture.WIDTH[kind]};' for kind, name, _ in fields)
    return ('float4 c0 : register(c0);\nstruct Out { ' + ' '.join(f'{kind} {name} : {semantic};' for kind, name, semantic in fields) + ' };\n'
            'Out Main(float2 at : POSITION) { Out o; float2 m = at * float2(500, 280); float4 screen = float4(at.x * .5 + .5, at.y * .5 + .5, 0, 1), position = float4(at, .5, 1); '
            'float3 view = float3(-.4, -.5, .75) * 6000, world = float3(m * 100, 0), normal = float3(0, 0, 1), tangent = float3(1, 0, 0), binormal = float3(0, 1, 0), weight = float3(.2, .3, .5); float2 uv = m / 44; '
            + body + ' return o; }')


def prepare(archive, output):
    output.mkdir(parents=True)
    samples, compiler = {}, materials.Compiler()
    raw, _ = farground.build(archive, samples=samples)
    (output / 'farground.bin').write_bytes(raw)
    (output / 'land.bin').write_bytes(farground.texture())
    (output / 'noise.bin').write_bytes(materials_fixture.picture())
    for n, (vs, ps, fields) in enumerate(samples.values()):
        for suffix, data in (('vs', vs), ('ps', ps), ('own', compiler(vertex(fields), 'Main', 'vs_3_0'))):
            (output / f'{n}.{suffix}').write_bytes(data)
    for name, program, place in (('edge', 'PSBorderMain', WHOLE), ('part', 'PSBorderMain', PART), ('base', 'PSMainBase', PART)):
        (output / f'{name}.own').write_bytes(compiler(vertex(samples[program][2], place), 'Main', 'vs_3_0'))
    (output / 'list.txt').write_text('\n'.join(samples) + '\n')
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', f'/I{ROOT / "native"}', str(HERE / 'farground_fixture.cpp'), f'/Fe:{output / "farground_fixture.exe"}',
                    f'/Fo:{output / "farground_fixture.obj"}', '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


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
    if not (output / 'farground_fixture.exe').exists():
        prepare(args.archive, output)
    result = subprocess.run([str(output / 'farground_fixture.exe'), str(args.runtime.resolve()) if args.runtime else '-', str(output)], env=fixture_card.environment(args.card, output / 'farground_fixture.exe'), capture_output=True, text=True, timeout=600)
    (output / 'result.txt').write_text(result.stdout)
    print(f'exit {result.returncode}\n{result.stdout}{result.stderr}')
    return result.returncode


if __name__ == '__main__':
    sys.exit(main())
