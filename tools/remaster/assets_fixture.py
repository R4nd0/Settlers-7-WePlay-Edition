r"""Build and run the texture override fixture (docs/REMASTER-ASSETS.md).

    python tools/remaster/assets_fixture.py --output work/assets/fixture-01 [--runtime <folder with d3d9on12.dll>] [--mode override] ...

All pictures are made here; no game data. Memory and time measurements belong
under tools/remaster/lease.py.
"""
import argparse
import hashlib
import os
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_pack as packs
import fixture_card

HERE, ROOT = Path(__file__).resolve().parent, Path(__file__).resolve().parents[2]


def identity(size, colour565):
    """Identity of the fixture's solid DXT1 originals."""
    block = struct.pack('<4H', colour565, colour565, 0, 0)
    return hashlib.sha256(struct.pack('<II4s', size, size, b'DXT1') + block * (size // 4) ** 2).hexdigest()


def dxt1(size, first, rest):
    """Chain with one colour in level 0 and another in all smaller levels."""
    return b''.join(struct.pack('<4H', c, c, 0, 0) * (max(1, (size >> n) // 4) ** 2) for n in range(size.bit_length()) for c in [first if n == 0 else rest])


def bc7(size, red, green, blue):
    """Solid colour in BC7 mode 6: 7-bit endpoints and one shared low bit each."""
    value, at = 1 << 6, 7
    for channel in (red, green, blue, 255):
        for _ in range(2):
            value |= (channel >> 1) << at
            at += 7
    block = (value | 3 << at).to_bytes(16, 'little')
    return b''.join(block * ((size >> n) // 4) ** 2 for n in range(packs.levels('BC7', size, size)))


def pack(folder):
    """green for red; damaged data for magenta; BC7 for white; an impossible size for grey."""
    with packs.Writer(folder) as out:
        out.add(identity(64, 0xf800), 'DXT1', 256, 256, 9, dxt1(256, 0x07e0, 0x001f))
        out.add(identity(64, 0xf81f), 'DXT1', 128, 128, 8, dxt1(128, 0x07e0, 0x07e0))
        out.add(identity(64, 0xffff), 'BC7', 256, 256, 7, bc7(256, 0x20, 0x80, 0xc0))
        out.add(identity(64, 0x8410), 'DXT1', 128, 128, 8, dxt1(128, 0x07e0, 0x07e0))
    rows = {r[0]: r for r in packs.read(folder)}
    with open(folder / 'pack.bin', 'r+b') as stream:
        stream.seek(rows[identity(64, 0xf81f)][5] + 5000)
        stream.write(b'damaged')
    index = bytearray((folder / 'index.bin').read_bytes())
    at = index.index(bytes.fromhex(identity(64, 0x8410)))
    struct.pack_into('<I', index, at + 76, 3)
    (folder / 'index.bin').write_bytes(index)


def compiler():
    finder = Path(os.environ['ProgramFiles(x86)']) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    place = subprocess.run([str(finder), '-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64', '-property', 'installationPath'],
                           capture_output=True, text=True, check=True).stdout.strip()
    system = os.environ['SystemRoot']  # a long inherited PATH breaks vcvarsall.bat
    clean = {k: v for k, v in os.environ.items() if k.upper() != 'PATH'} | {'PATH': f'{system}\\System32;{system}'}
    lines = subprocess.run(f'call "{place}\\VC\\Auxiliary\\Build\\vcvarsall.bat" x64_x86 >nul && set', shell=True, capture_output=True, text=True, check=True, env=clean).stdout.splitlines()
    return dict(line.split('=', 1) for line in lines if '=' in line and not line.startswith('='))


def build(output):
    output.mkdir(parents=True, exist_ok=True)
    environment = compiler()
    subprocess.run(['cl.exe', '/nologo', '/std:c++17', '/EHsc', '/MT', '/W4', '/WX', '/O2', str(HERE / 'assets_fixture.cpp'), f'/Fe:{output / "assets_fixture.exe"}', f'/Fo:{output / "assets_fixture.obj"}',
                    '/link', '/LARGEADDRESSAWARE', '/DYNAMICBASE', '/NXCOMPAT', '/Brepro'], check=True, env=environment, executable=next(
                        str(Path(p) / 'cl.exe') for p in environment.get('Path', environment.get('PATH', '')).split(';') if p and (Path(p) / 'cl.exe').is_file()))
    pack(output / 'pack')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--runtime', type=Path, help='default: the runtime of Windows')
    parser.add_argument('--mode', choices=('override', 'memory', 'formats'), action='append')
    fixture_card.option(parser)
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('Use a folder below work/.')
    if not (output / 'assets_fixture.exe').exists():
        build(output)
    code = 0
    for mode in args.mode or ['formats', 'override']:
        result = subprocess.run([str(output / 'assets_fixture.exe'), str(args.runtime.resolve()) if args.runtime else '-', str(output / 'pack'), mode], env=fixture_card.environment(args.card, output / 'assets_fixture.exe'), capture_output=True, text=True, timeout=300)
        (output / f'{mode}{"-" + args.runtime.name if args.runtime else ""}.txt').write_text(result.stdout)
        print(f'[{mode}] exit {result.returncode}\n{result.stdout}{result.stderr}')
        code = code or result.returncode
    return code


if __name__ == '__main__':
    sys.exit(main())
