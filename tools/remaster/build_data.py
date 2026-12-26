r"""Remaster data for On12: the one table of parts (docs/REMASTER-PACKAGE.md).

    python -I -B build_data.py <Gfx.bba> <fresh output directory> <part> ...

A part with ``own`` is our own picture without game data. It needs numpy, so
tools/installer/on12_package.py makes it when the payload is assembled. Every
other part is derived from the player's archive: on12_pipeline runs this file
with the launcher's Python (standard library only) and the Windows shader
compiler. One JSON line per finished part goes to stdout, and twice a second one with the
progress (Farm.progress); a part that fails does not stop the others. The archive is only read.

Farm does the work: one queue for all parts, on all processors but one or two. A program the vendor variants share is compiled once.

A new part is one entry in PARTS. Its sources go into the payload and into the
cache key, so changing one of them rebuilds the data on the next start.
"""
import concurrent.futures
import contextlib
import functools
import hashlib
import json
import os
import struct
import sys
import threading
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
    PART.name = name
    try:
        raw = PARTS[name].make(archive)
        with open(output / name, 'wb') as stream:
            stream.write(raw)
            stream.flush()
            os.fsync(stream.fileno())
        result = dict(bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest())
    except Exception as error:  # noqa: BLE001 - one part never stops another
        # Another archive fails again; a missing file or memory may be there next time.
        result = dict(failed=reason(error), final=not isinstance(error, (OSError, MemoryError)))
    return dict(part=name, seconds=round(time.perf_counter() - started, 2), **result)


def processors():
    # The count this process may use where Python knows it (3.13).
    return max(1, getattr(os, 'process_cpu_count', os.cpu_count)() or 1)


def workers(count):
    """Processors for the work: the player's PC stays usable. More than 16 gain nothing and cost memory."""
    return max(1, min(16, count - (2 if count > 4 else 1)))


# Seconds of the long programs and of a class map on the PC of docs/REMASTER-PACKAGE.md; half the time with all
# threads busy. They only decide the order and weigh the progress; the remaining time follows the speed of this PC.
SECONDS = {'River': 12, 'Border': 8, 'FxSkyCover': 7.8, 'Ocean': 3.3, 'UnitsSkinSpecular': 6, 'UnitsSkin': 1.2, 'UnitsSurface': .7,
           'Falls': .6, 'Basin': .6, 'Lava': .6, 'Fx': .3, 'Remaster_PS': .6, 'class': .4}
# What a part takes in all, and the order in which they are finished (Farm.take); more than the jobs
# known so far as long as its thread has not asked for all of them.
WORK = {'farground.bin': 1, 'foliage.bin': 1, 'cloth.bin': 1, 'roads.bin': 2, 'effects.bin': 10,
        'materials.bin': 15, 'classes.bin': 48, 'units.bin': 36, 'water.bin': 51}
PART = threading.local()  # .name: the part this thread makes


def seconds(name):
    return next((value for start, value in SECONDS.items() if name.startswith(start)), .1)


class Job:
    def __init__(self, part, name, run):
        self.part, self.cost, self.run, self.future, self.started, self.taken = part, seconds(name), run, concurrent.futures.Future(), None, None


class Farm:
    """Worker threads for the shader compiler (outside Python's lock) and for the class maps (a process per thread)."""

    def __init__(self, archive, count):
        self.archive, self.count = archive, count
        self.ready, self.queue, self.jobs, self.known, self.end = threading.Condition(), [], [], {}, False
        self.began, self.helpers = time.perf_counter(), []
        self.threads = [threading.Thread(target=self.work, daemon=True) for _ in range(count)]
        for thread in self.threads:
            thread.start()

    def submit(self, name, run, key=None):
        with self.ready:
            if key is not None and key in self.known:
                return self.known[key].future
            job = Job(getattr(PART, 'name', None), name, run)
            self.jobs.append(job)
            if key is not None:
                self.known[key] = job
            self.queue.append(job)
            self.ready.notify()
            return job.future

    def take(self):
        """Part after part, so that a cancelled build keeps many finished ones; but a job so long that
        the end would wait for it alone goes first."""
        longest = max(self.queue, key=lambda job: job.cost)
        if longest.cost * 1.2 < sum(job.cost for job in self.queue) / self.count:
            rank = {name: n for n, name in enumerate(WORK)}
            longest = min(self.queue, key=lambda job: (rank.get(job.part, -1), -job.cost))
        self.queue.remove(longest)
        return longest

    def work(self):
        local = {}
        while True:
            with self.ready:
                while not self.queue and not self.end:
                    self.ready.wait()
                if self.end:
                    return
                job = self.take()
                job.started = time.perf_counter()
            try:
                job.future.set_result(job.run(local))
            except BaseException as error:  # noqa: BLE001 - it belongs to the part that waits
                job.future.set_exception(error)
            job.taken = time.perf_counter() - job.started

    # -- materials.Compiler.farm
    def expect(self, compiler, text, entry, profile):
        whole = hashlib.sha256(text.encode('latin1')).digest()
        with self.ready:
            words = self.known.get(whole)
        if words is None:
            words = compiler.preprocessed(text)
            words = whole if words is None else hashlib.sha256(words).digest()
            with self.ready:
                self.known[whole] = words
        return self.submit(entry, lambda _: compiler.compile(text, entry, profile), (words, entry, profile))

    def program(self, *asked):
        return self.expect(*asked).result()

    # -- material_classes.build
    def classes(self, bases):
        import material_classes

        def run(base, local):
            if 'helper' not in local:
                local['helper'] = material_classes.Helper(self.archive, source())
                self.helpers.append(local['helper'])
            return local['helper'](base)
        futures = [self.submit('class', functools.partial(run, base)) for base in bases]
        return [future.result() for future in futures]

    def close(self):
        with self.ready:
            self.end = True
            self.ready.notify_all()
        for helper in self.helpers:
            helper.close()

    def progress(self, finished):
        """({part: share done}, seconds left or None, jobs done)"""
        now, shares, rest, made, longest = time.perf_counter(), {}, 0, 0, 0
        with self.ready:
            jobs = list(self.jobs)
        done = [job for job in jobs if job.taken is not None]
        cost, taken = sum(job.cost for job in done), sum(job.taken for job in done)
        # Seconds of this PC, busy as it is, per second of the table; the first short jobs promise too much.
        speed = max(taken / cost if cost > 2 else 0, 1 + min(self.count, 12) / 12)
        for name in WORK.keys() | {job.part for job in jobs if job.part}:
            own = [job for job in jobs if job.part == name]
            whole, sofar = max(WORK.get(name, 1), sum(job.cost for job in own), .1), 0
            for job in own:
                if job.taken is not None:
                    sofar += job.cost
                elif job.started is not None:
                    share = min(.9, .9 * (now - job.started) / (job.cost * speed))
                    sofar += job.cost * share
                    longest = max(longest, job.cost * (1 - share))
                else:
                    longest = max(longest, job.cost)
            shares[name] = 1 if name in finished else min(.99, sofar / whole)
            rest += 0 if name in finished else max(0, whole - sofar)
            made += sofar
        # As fast as so far (the start with the archive counts), and never less than the longest job still needs.
        return shares, max(rest * (now - self.began) / made, longest * speed) if cost > 2 else None, len(done)


_source = {}


def source():
    return _source['shared']


@contextlib.contextmanager
def shared(archive, farm):
    """One reading of the archive and of its shader libraries for all parts, and the farm for the compiler."""
    import assets_inventory
    import materials
    from tools.graphics_lab import on12_motion_scene as scene
    single, family = assets_inventory.Source, scene.Family
    whole = _source['shared'] = single(archive)
    # A part closes what it opened; this one stays open for the others.
    assets_inventory.Source = lambda path: type('Shared', (), dict(archive=whole.archive, identity=whole.identity, names=whole.names, read=whole.read, close=lambda self: None))()
    known = functools.cache(lambda resource: family(whole.archive, resource, whole.read))
    scene.Family, materials.Compiler.farm = lambda archive, resource, read: known(resource), farm
    try:
        yield
    finally:
        assets_inventory.Source, scene.Family, materials.Compiler.farm = single, family, None
        whole.close()


def main(argv):
    archive, output, names = Path(argv[1]), Path(argv[2]), argv[3:]
    farm, finished = Farm(archive, workers(processors())), set()
    say = lambda value: print(json.dumps(value), flush=True)  # a closed pipe (the launcher is gone) ends us
    with contextlib.ExitStack() as stack:
        stack.callback(farm.close)
        try:
            stack.enter_context(shared(archive, farm))
        except Exception:  # noqa: BLE001 - every part then names the reason itself
            pass
        pool = stack.enter_context(concurrent.futures.ThreadPoolExecutor(max(1, len(names))))
        waiting = {pool.submit(build, archive, output, name) for name in names}
        while waiting:
            done, waiting = concurrent.futures.wait(waiting, .5, concurrent.futures.FIRST_COMPLETED)
            for one in done:
                finished.add(one.result()['part'])
                say(one.result())
            shares, left, jobs = farm.progress({*finished, *(WORK.keys() - set(names))})
            say(dict(progress={name: round(shares.get(name, 0), 3) for name in names}, left=left and round(left, 1), work=WORK, jobs=jobs))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
