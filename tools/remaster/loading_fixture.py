r"""Build and run the fixture of the runtime's loading aids (docs/ON12-LOADING.md).

    python tools/remaster/lease.py run --holder <id> -- python tools/remaster/loading_fixture.py --output work/loading/f1 --runtime <folder>

Small static buffers lie in their own memory only on a card with memory of its
own, so use the test card below the lease; a run takes about 40 seconds.
"""
import argparse
import os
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
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', str(HERE / 'loading_fixture.cpp'), f'/Fe:{output / "loading_fixture.exe"}', f'/Fo:{output / "loading_fixture.obj"}',
                    '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=cl)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--runtime', type=Path, required=True)
    parser.add_argument('--mode', choices=('memory', 'picture', 'store'), action='append')
    parser.add_argument('--build-only', action='store_true')
    fixture_card.option(parser)
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('Use a folder below work/.')
    program = output / 'loading_fixture.exe'
    if not program.exists():
        build(output)
    if args.build_only:
        return 0
    code, salt = 0, str(int.from_bytes(os.urandom(2), 'little') % 9000 + 1)  # programs no driver cache knows
    for mode in args.mode or ['memory', 'picture', 'store']:
        for extra in ([['1', salt], ['2', salt], ['3', salt]] if mode == 'store' else [[]]):
            result = subprocess.run([str(program), str(args.runtime.resolve()), str(output), mode, *extra], env=fixture_card.environment(args.card, program), capture_output=True, text=True, timeout=120)
            print(f'[{" ".join([mode, *extra[:1]])}] exit {result.returncode}\n{result.stdout}{result.stderr}', flush=True)
            code = code or result.returncode
    return code


if __name__ == '__main__':
    sys.exit(main())
