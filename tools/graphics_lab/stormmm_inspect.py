"""Read-only integrity check of S7's StormMM allocator in an owned lab client.

The world-exit crash (docs/WORLD-EXIT-CRASH-20261201.md) is StormMM free()
(D351D0) unlinking a block whose header (ptr-0x34) has next == NULL. This
tool walks, without stopping the game:

- the OnlineCore registry list at [13785C0] that the exit path frees, and
- the allocator's doubly linked block chain (next +0x2C, prev +0x30),

and reports every block whose neighbours do not point back to it.
Ubisoft History 1.12.1395 lab clients only.

    python -m tools.graphics_lab.stormmm_inspect <case> [--repeat N --interval S | --until-exit --interval S]
"""
import argparse
import ctypes
import json
from pathlib import Path
import struct
import time

from .on12_background_pacing import UBISOFT_HISTORY_SHA256, _need, _read, k

REGISTRY = 0x13785C0
ALLOCATOR_POINTER = 0x135D9F0
HEADER = 0x34
NEXT, PREV = 0x2C, 0x30


def u32(handle, address):
    return struct.unpack('<I', _read(handle, address, 4))[0]


def header(handle, block):
    return dict(next=u32(handle, block + NEXT), prev=u32(handle, block + PREV))


def consistent(handle, block):
    try:
        h = header(handle, block)
        if not h['next'] or not h['prev']:
            return False, h
        return (u32(handle, h['next'] + PREV) == block and u32(handle, h['prev'] + NEXT) == block), h
    except OSError:
        return False, None


IMAGE = range(0x400000, 0x14E7000)


def registry_objects(handle):
    """Objects registered at [13785C0]: {first, last, end, count}; each object's
    first dword links to the next one (intrusive, NULL- or end-terminated).
    The exit loop at E6E7F0 unregisters [registry+4] and passes it to StormMM
    free, so every object still registered then must own a StormMM header."""
    registry = u32(handle, REGISTRY)
    if not registry:
        return None, []
    first, last, end, count = (u32(handle, registry + 4 * i) for i in range(4))
    objects, node = [], first
    while node and node != end and len(objects) < 4096:
        ok, _ = consistent(handle, node - HEADER)
        words = [u32(handle, node + 4 * i) for i in range(1, 6)]
        objects.append(dict(object=hex(node), own_block=ok,
                            image_words=[hex(w) for w in words if w in IMAGE]))
        node = u32(handle, node)
    return dict(registry=hex(registry), last=hex(last), count=count), objects


def embedded_groups(objects):
    """Group registered objects without an own StormMM header by 64 KiB region."""
    groups = {}
    for entry in objects:
        if not entry['own_block']:
            groups.setdefault(hex(int(entry['object'], 16) & ~0xFFFF), []).append(entry['object'])
    result = []
    for region, members in groups.items():
        values = sorted(int(m, 16) for m in members)
        strides = sorted({b - a for a, b in zip(values, values[1:])})
        result.append(dict(region=region, objects=len(values), first=hex(values[0]), strides=[hex(s) for s in strides[:4]]))
    return result


def inspect(handle, chain_limit=400000, chain=True):
    report = dict(allocator=hex(u32(handle, ALLOCATOR_POINTER)), broken=[])
    head, objects = registry_objects(handle)
    report['registry'] = head
    report['registry_count'] = len(objects)
    report['registry_without_own_block'] = sum(not e['own_block'] for e in objects)
    report['embedded_groups'] = embedded_groups(objects)
    report['registry_objects'] = objects
    # Walk the whole block chain from the first own-block registry object.
    own = [e for e in objects if e['own_block']]
    start = int(own[0]['object'], 16) - HEADER if own and chain else None
    if start:
        block, steps = start, 0
        while steps < chain_limit:
            ok, h = consistent(handle, block)
            if not ok:
                report['broken'].append(dict(where='chain', block=hex(block), header=h, step=steps))
                break
            block, steps = h['next'], steps + 1
            if block == start:
                break
        report['chain_blocks'] = steps
        report['chain_closed'] = block == start
    return report


def alive(handle):
    code = ctypes.c_ulong()
    return bool(k.GetExitCodeProcess(handle, ctypes.byref(code))) and code.value == 259


def run(case, repeat=1, interval=30.0, until_exit=False):
    """Inspect `repeat` times, or with until_exit every `interval` seconds until
    the client ends; the last complete snapshot (closest to the exit path) is
    kept in <case>/stormmm-last.private.json."""
    case = Path(case)
    owned = json.loads((case / 'owned.private.json').read_text())
    if owned['sha256'] != UBISOFT_HISTORY_SHA256:
        raise ValueError('Only Ubisoft History lab clients are supported.')
    handle = k.OpenProcess(0x1410, False, owned['pid'])
    _need(handle)
    results, n = [], 0
    try:
        while (until_exit and alive(handle)) or (not until_exit and n < repeat):
            started = time.monotonic()
            try:
                r = inspect(handle, chain=not until_exit)
                (case / 'stormmm-last.private.json').write_text(json.dumps(r | dict(time=time.strftime('%H:%M:%S')), indent=1))
            except OSError as error:
                r = dict(error=str(error))
            r['seconds'] = round(time.monotonic() - started, 2)
            r['time'] = time.strftime('%H:%M:%S')
            results.append({key: r[key] for key in r if key != 'registry_objects'})
            if not until_exit or n % 20 == 0:
                print(json.dumps(results[-1]), flush=True)
            n += 1
            if until_exit or n < repeat:
                time.sleep(interval)
    finally:
        k.CloseHandle(handle)
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('case')
    parser.add_argument('--repeat', type=int, default=1)
    parser.add_argument('--interval', type=float, default=30.0)
    parser.add_argument('--until-exit', action='store_true', help='registry only, poll until the client ends')
    a = parser.parse_args()
    run(a.case, a.repeat, a.interval, a.until_exit)
