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


def prepare(archive, output):
    output.mkdir(parents=True)
    samples, compiler = {}, materials.Compiler()
    raw, _ = effects.build(archive, samples=samples)
    (output / 'effects.bin').write_bytes(raw)
    (output / 'noise.bin').write_bytes(materials_fixture.picture())
    for n, (vs, ps) in enumerate(samples.values()):
        for suffix, data in (('vs', vs), ('ps', ps), ('own', compiler(vertex(compiler.listing(ps)), 'Main', 'vs_3_0'))):
            (output / f'{n}.{suffix}').write_bytes(data)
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
