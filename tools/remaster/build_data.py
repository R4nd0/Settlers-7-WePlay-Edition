r"""Remaster data for On12: the one table of parts (docs/REMASTER-PACKAGE.md).

    python -I -B build_data.py <Gfx.bba> <fresh output directory> <part> ...

A part with ``own`` is our own picture without game data. It needs numpy, so
tools/installer/on12_package.py makes it when the payload is assembled. Every
other part is derived from the player's archive: on12_pipeline runs this file
with the launcher's Python (standard library only) and the Windows shader
compiler. One JSON line per part goes to stdout; a part that fails does not
stop the others. The archive is only read.

A new part is one entry in PARTS. Its sources go into the payload and into the
cache key, so changing one of them rebuilds the data on the next start.
"""
import concurrent.futures
import functools
import hashlib
import json
import os
import struct
import sys
import time
from pathlib import Path
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan')]
# Modules every archive part needs, besides on12_package.GENERATOR_SOURCES.
SHARED = tuple('tools/remaster/' + name for name in ('build_data.py', 'materials.py', 'assets_inventory.py', 'assets_formats.py'))


class Part(NamedTuple):
    target: str           # name of the copy beside the host
    make: object          # make(archive) -> bytes; make() for an own picture
    sources: tuple = ()   # files of this part alone, relative to the repository
    own: bool = False


def programs(module):
    """The module's build(archive) -> (bytes, report)."""
    def make(archive):
        return __import__(module).build(archive)[0]
    return make


@functools.cache
def ground():
    import materials
    return {kind: struct.pack('<8s2I', b'S7ROCK01', image.shape[0], image.shape[0].bit_length()) + materials.chain(image, keep)
            for kind, image, keep in materials.textures()}


def water_detail():
    import water
    return water.texture()[0]


PARTS = {
    'materials.bin': Part('on12-materials.private.bin', programs('materials'), ('native/remaster_material.hlsl', 'native/remaster_material_props.hlsl')),
    'classes.bin': Part('on12-material-classes.private.bin', programs('material_classes'), ('tools/remaster/material_classes.py', 'tools/remaster/material_regions.py', 'tools/remaster/props.py')),
    'surfaces.bin': Part('on12-material-surfaces.private.bin', lambda: __import__('surfaces').texture(), own=True),
    'water.bin': Part('on12-water-programs.private.bin', programs('water'), ('tools/remaster/water.py', 'native/remaster_water.hlsl', 'native/remaster_water_scene.hlsl')),
    'foliage.bin': Part('on12-foliage-programs.private.bin', programs('foliage'), ('tools/remaster/foliage.py', 'native/remaster_foliage.hlsl', 'native/remaster_material.hlsl', 'native/remaster_material_props.hlsl')),
    'roads.bin': Part('on12-roads-programs.private.bin', programs('roads'), ('tools/remaster/roads.py', 'native/remaster_roads.hlsl')),
    'farground.bin': Part('on12-farground-programs.private.bin', programs('farground'), ('tools/remaster/farground.py', 'native/remaster_farground.hlsl')),
    'farground-land.bin': Part('on12-farground-land.private.bin', lambda: __import__('farground').texture(), own=True),
    'effects.bin': Part('on12-effects-programs.private.bin', programs('effects'), ('tools/remaster/effects.py', 'native/remaster_fx.hlsl', 'native/remaster_fx_sky.hlsl')),
    'units.bin': Part('on12-units-programs.private.bin', programs('units'), ('tools/remaster/units.py', 'native/remaster_units.hlsl', 'native/remaster_material.hlsl', 'native/remaster_material_props.hlsl')),
    'cloth.bin': Part('on12-cloth-programs.private.bin', programs('cloth'), ('tools/remaster/cloth.py', 'native/remaster_cloth.hlsl')),
    'rock.bin': Part('on12-material-rock.private.bin', lambda: ground()['rock'], own=True),
    'grass.bin': Part('on12-material-grass.private.bin', lambda: ground()['grass'], own=True),
    'soil.bin': Part('on12-material-soil.private.bin', lambda: ground()['soil'], own=True),
    'water-detail.bin': Part('on12-water-detail.private.bin', water_detail, own=True),
    'roads-detail.bin': Part('on12-roads-detail.private.bin', lambda: __import__('roads').texture(), own=True),
}


def sources():
    """Repository files the generator needs for all archive parts."""
    return tuple(dict.fromkeys((*SHARED, *(name for part in PARTS.values() if not part.own for name in part.sources))))


def table():
    """The payload's remaster.json: what the launcher has to know about each part."""
    return {name: dict(target=part.target, own=part.own, sources=[] if part.own else list(part.sources)) for name, part in PARTS.items()}


def reason(error):
    """Short, without local paths."""
    text = getattr(error, 'strerror', None) or str(error)  # strerror leaves out the file name
    return f'{type(error).__name__}: {text}'[:200]


def build(archive, output, name):
    started = time.perf_counter()
    try:
        raw = PARTS[name].make(archive)
        (output / name).write_bytes(raw)
        result = dict(bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest())
    except Exception as error:  # noqa: BLE001 - one part never stops another
        # Another archive fails again; a missing file or memory may be there next time.
        result = dict(failed=reason(error), final=not isinstance(error, (OSError, MemoryError)))
    return dict(part=name, seconds=round(time.perf_counter() - started, 2), **result)


def processors():
    # The count this process may use where Python knows it (3.13).
    return max(1, getattr(os, 'process_cpu_count', os.cpu_count)() or 1)


def main(argv):
    # Threads: nearly all the time is spent in the Windows compiler, outside Python's lock.
    # No more parts at once than processors: on a slow PC some parts are then complete when
    # the launcher's time is up, and the next start goes on with the rest.
    with concurrent.futures.ThreadPoolExecutor(processors()) as pool:
        for done in concurrent.futures.as_completed([pool.submit(build, Path(argv[1]), Path(argv[2]), name) for name in argv[3:]]):
            print(json.dumps(done.result()), flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
