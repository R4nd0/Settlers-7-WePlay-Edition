r"""Build and run the roads fixture (docs/REMASTER-ROADS.md).

    python tools/remaster/lease.py run --holder P3 -- python tools/remaster/roads_fixture.py \
        --archive <Gfx.bba> --runtime <product On12 folder> --output work/roads/fixture-01

Draws an own picture with the player's original road and yard programs and the replacements on
the product's D3D9On12 runtime. The output holds compiled game programs: private.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture
import fixture_card
import roads
import materials
import materials_fixture

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]


def vertex(listing, strip=False):
    """Own vertex program for the inputs a pixel program declares: smooth values from -1 to 1 over the picture."""
    names = [name.upper().replace('DCL_', '') for name in re.findall(r'(dcl_(?:texcoord|color)\d*)(?:_\w+)? v\d+', listing)]
    fields = ''.join(f' float4 v{n} : {name};' for n, name in enumerate(names))
    body = ' '.join(f'o.v{n} = float4(sin(at.x * {n + 1}.3 + {n}), cos(at.y * {n + 1}.7), sin(at.x * 2.1 - at.y * {n + 1}), 1);' for n in range(len(names)))
    body += ' o.v%d.z += g_Depth.x;' % names.index('TEXCOORD3') if strip else ''  # view depth of a road
    return f'float4 g_Depth : register(c250);\nstruct Out {{ float4 at : POSITION;{fields} }};\nOut Main(float2 at : POSITION) {{ Out o; o.at = float4(at, .5, 1); {body} return o; }}'


def prepare(archive, output):
    output.mkdir(parents=True)
    samples, compiler = {}, materials.Compiler()
    raw, _ = roads.build(archive, samples=samples)
    (output / 'roads.bin').write_bytes(raw)
    (output / 'roads-detail.bin').write_bytes(roads.texture())
    (output / 'noise.bin').write_bytes(materials_fixture.picture())
    for n, (name, (vs, ps)) in enumerate(samples.items()):
        for suffix, data in (('vs', vs), ('ps', ps), ('own', compiler(vertex(compiler.listing(ps), name.startswith('PS_Main')), 'Main', 'vs_3_0'))):
            (output / f'{n}.{suffix}').write_bytes(data)
    (output / 'list.txt').write_text('\n'.join(samples) + '\n')
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', f'/I{ROOT / "native"}', str(HERE / 'roads_fixture.cpp'), f'/Fe:{output / "roads_fixture.exe"}',
                    f'/Fo:{output / "roads_fixture.obj"}', '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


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
    if not (output / 'roads_fixture.exe').exists():
        prepare(args.archive, output)
    result = subprocess.run([str(output / 'roads_fixture.exe'), str(args.runtime.resolve()) if args.runtime else '-', str(output)], env=fixture_card.environment(args.card, output / 'roads_fixture.exe'), capture_output=True, text=True, timeout=600)
    (output / 'result.txt').write_text(result.stdout)
    print(f'exit {result.returncode}\n{result.stdout}{result.stderr}')
    return result.returncode


if __name__ == '__main__':
    sys.exit(main())
