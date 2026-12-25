r"""Build and run the foliage fixture (docs/REMASTER-FOLIAGE.md).

    python tools/remaster/lease.py run --holder V1 -- python tools/remaster/foliage_fixture.py \
        --archive <Gfx.bba> --runtime <product On12 folder> --output work/foliage/fixture-01

Draws an own picture with the player's original tree and plant programs and the replacements on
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
import foliage
import materials
import materials_fixture

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]


def vertex(listing, place=False):
    """Own vertex program for the inputs a pixel program declares: smooth values from -1 to 1 over the picture."""
    names = [name.upper().replace('DCL_', '') for name in re.findall(r'(dcl_(?:texcoord|color)\d*)(?:_\w+)? v\d+', listing)]
    names += ['TEXCOORD7'] * place
    fields = ''.join(f' float4 v{n} : {name};' for n, name in enumerate(names))
    body = ' '.join(f'o.v{n} = float4(sin(at.x * {n + 1}.3 + {n}), cos(at.y * {n + 1}.7), sin(at.x * 2.1 - at.y * {n + 1}), 1);' for n in range(len(names)))
    return f'struct Out {{ float4 at : POSITION;{fields} }};\nOut Main(float2 at : POSITION) {{ Out o; o.at = float4(at, .5, 1); {body} return o; }}'


def prepare(archive, output):
    output.mkdir(parents=True)
    samples, compiler = {}, materials.Compiler()
    raw, _ = foliage.build(archive, samples=samples)
    (output / 'foliage.bin').write_bytes(raw)
    (output / 'noise.bin').write_bytes(materials_fixture.picture())
    for n, (vs, ps, *patched) in enumerate(samples.values()):
        for suffix, data in (('vs', vs), ('ps', ps), ('own', compiler(vertex(compiler.listing(ps), bool(patched)), 'Main', 'vs_3_0'))):
            (output / f'{n}.{suffix}').write_bytes(data)
    (output / 'list.txt').write_text('\n'.join(samples) + '\n')
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', f'/I{ROOT / "native"}', str(HERE / 'foliage_fixture.cpp'), f'/Fe:{output / "foliage_fixture.exe"}',
                    f'/Fo:{output / "foliage_fixture.obj"}', '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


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
    if not (output / 'foliage_fixture.exe').exists():
        prepare(args.archive, output)
    result = subprocess.run([str(output / 'foliage_fixture.exe'), str(args.runtime.resolve()) if args.runtime else '-', str(output)], env=fixture_card.environment(args.card, output / 'foliage_fixture.exe'), capture_output=True, text=True, timeout=600)
    (output / 'result.txt').write_text(result.stdout)
    print(f'exit {result.returncode}\n{result.stdout}{result.stderr}')
    return result.returncode


if __name__ == '__main__':
    sys.exit(main())
