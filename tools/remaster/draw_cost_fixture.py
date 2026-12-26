r"""Build and run the fixture of the runtime's draw cost (docs/ON12-DRAW-CPU.md).

    python tools/remaster/draw_cost_fixture.py --output work/draw/f1 --runtime <folder> --card "Radeon(TM) Graphics"

picture: every switch alone, all and none must draw the same bytes; the hashes compare two runtimes. cost: time
of the runtime's thread per frame of 4,000 authored draws, switches off and on
in turn. parts: what one kind of change costs a draw. soak: 90 seconds of frames with
the switches --value, for a device that is lost. sample: where that thread's time goes, named with --map <link map>
(100 times the row of parts, from 1, added to --value: only that kind of draw).
The test card needs the lease (tools/remaster/lease.py).
"""
import argparse
import bisect
import collections
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_fixture
import fixture_card

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]


def build(output):
    output.mkdir(parents=True, exist_ok=True)
    environment = assets_fixture.compiler()
    cl = next(str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file())
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', str(HERE / 'draw_cost_fixture.cpp'), f'/Fe:{output / "draw_cost_fixture.exe"}', f'/Fo:{output / "draw_cost_fixture.obj"}',
                    '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


def symbols(path):
    """Functions of a link map: sorted relative addresses and their names."""
    text = path.read_text(errors='replace')
    base = int(re.search(r'Preferred load address is ([0-9a-fA-F]+)', text).group(1), 16)
    rows = sorted({(int(m.group(2), 16) - base, m.group(1)) for m in re.finditer(r'^ 0001:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{8}) f', text, re.M)})
    return [r[0] for r in rows], [r[1] for r in rows]


def shares(samples, link_map, rows=40):
    starts, names = symbols(link_map)

    def name(address):
        at = bisect.bisect_right(starts, address) - 1
        return names[at] if at >= 0 else '?'
    modules, own, inclusive, total = collections.Counter(), collections.Counter(), collections.Counter(), 0
    for line in samples.read_text().splitlines()[1:]:
        module, address, caller = line.rsplit(' ', 2)
        total += 1
        modules[module] += 1
        if module.lower() == 'd3d9on12.dll':
            own[name(int(address))] += 1
        elif int(caller):
            inclusive[f'{name(int(caller))} -> {module}'] += 1
    for title, table in (('modules', modules), ('in the runtime', own), ('called by the runtime', inclusive)):
        print(f'{title}:')
        for key, value in table.most_common(rows):
            print(f'  {100 * value / total:5.1f} %  {key}')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--runtime', type=Path, required=True)
    parser.add_argument('--mode', choices=('picture', 'cost', 'parts', 'sample', 'soak'), action='append')
    parser.add_argument('--value', default='0', help='cost: frames a run; parts, sample, soak: switches')
    parser.add_argument('--map', type=Path)
    parser.add_argument('--build-only', action='store_true')
    fixture_card.option(parser)
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('Use a folder below work/.')
    program = output / 'draw_cost_fixture.exe'
    if not program.exists():
        build(output)
    if args.build_only:
        return 0
    code = 0
    for mode in args.mode or ['picture', 'cost']:
        result = subprocess.run([str(program), str(args.runtime.resolve()), str(output), mode, args.value], env=fixture_card.environment(args.card, program), capture_output=True, text=True, timeout=115)
        print(f'[{mode}] exit {result.returncode}\n{result.stdout}{result.stderr}', flush=True)
        code = code or result.returncode
        if mode == 'sample' and not result.returncode and args.map:
            shares(output / 'samples.txt', args.map)
    return code


if __name__ == '__main__':
    sys.exit(main())
