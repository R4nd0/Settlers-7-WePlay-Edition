r"""Build and run the fixture of the filled sides (docs/REMASTER-UI.md).

    python tools/remaster/ui_fixture.py --output work/ui/fixture-01
    python tools/remaster/lease.py run --holder U1 -- python tools/remaster/ui_fixture.py \\
        --archive <Gfx.bba> --runtime <product On12 folder> --output work/ui/fixture-01

Without an archive only the layout is checked. The output holds pictures
of the game: private.
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture
import fixture_card

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]
PICTURES = ('gui_techboard.dds', 'gui_trade_map_large.dds', 'gui_trade_map.dds', 'ui2.dds', 'splash.dds', *(f'Campaign01/map{n:02}.dds' for n in range(1, 13)))


def build(output):
    output.mkdir(parents=True, exist_ok=True)
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', f'/I{ROOT / "native"}', str(HERE / 'ui_fixture.cpp'), f'/Fe:{output / "ui_fixture.exe"}',
                    f'/Fo:{output / "ui_fixture.obj"}', '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)
    return output / 'ui_fixture.exe'


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--archive', type=Path)
    parser.add_argument('--runtime', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    fixture_card.option(parser)
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('Use a folder below work/.')
    program = build(output)
    runs = [['layout']]
    if args.archive:
        import assets_inventory
        source = assets_inventory.Source(args.archive)
        for name in PICTURES:
            (output / Path(name).name).write_bytes(source.read('Graphics/Textures/GUI/' + name))
        runs.append(['draw', str(args.runtime.resolve()) if args.runtime else '-', str(output)])
    code = 0
    for run in runs:
        result = subprocess.run([str(program), *run], env=fixture_card.environment(args.card, program), capture_output=True, text=True, timeout=110)
        (output / f'{run[0]}.txt').write_text(result.stdout)
        print(f'{run[0]}: exit {result.returncode}\n{result.stdout}{result.stderr}')
        code = code or result.returncode
    return code


if __name__ == '__main__':
    sys.exit(main())
