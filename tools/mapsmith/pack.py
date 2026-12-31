"""Add map folders to a copy of Maps.bba; the maps that are already in it stay byte for byte.

    python tools/mapsmith/pack.py Maps.bba new-Maps.bba work/w01_m01_Name [more map folders]
"""
import mmap
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'lan'))
from bba import Archive


def pack(source, target, folders):
    target = Path(target)
    if target.exists():
        raise FileExistsError(target)
    files = {f'Maps/Skirmish/{folder.name}/{file.name}': file.read_bytes()
             for folder in map(Path, folders) for file in sorted(folder.iterdir())}
    with open(source, 'rb') as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        target.write_bytes(Archive(raw, copy=False).add(files))
    with open(target, 'rb') as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as raw:
        archive = Archive(raw, copy=False)
        for name, data in files.items():
            if archive.read(name) != data:
                raise ValueError(f'{name} does not read back')
        archive = None
    return len(files)


if __name__ == '__main__':
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    print(pack(sys.argv[1], sys.argv[2], sys.argv[3:]), 'files added')
