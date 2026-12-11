"""Resource locations of the skirmish maps, per sector (read from Maps.bba, nothing is written).

MapData.bin.gz (a 'bin1' container, not gzip) lists every map entity by name, followed by
a count word and three floats: world x, world y and the amount. SectorData.xml holds the
sector borders as cell coordinates (loops of int32 pairs). The cell size is found with the
players' castles (Info.xml): a castle must lie in its own sector.

    python tools/ai-modding/map_resources.py work/ai-lab/gold-1/Data/Base/BBA/Maps.bba \\
        s02_m06_Grassland_Mesa s00_m03_Glacier_Vale --json work/ai-lab/map-resources.json
"""
import argparse
import collections
import json
import mmap
from pathlib import Path
import re
import struct
import sys
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'lan'))
from bba import Archive  # noqa: E402

RESOURCES = ('StonePile', 'IronMine', 'GoldMine', 'CoalMine', 'FishingGround', 'HuntingGroundSpawn')
CELL = 100.0  # world units per sector cell, checked against the castles


def sectors(raw):
    """Sector polygons: index -> list of loops, each a list of (x, y) cells."""
    root = ET.fromstring(raw)
    result = []
    for sector in root.iter('Sector'):
        loops = []
        for loop in sector.findall('Loop'):
            points = loop.findtext('BorderPoints')
            if points:
                values = struct.unpack(f'<{len(points.split()) // 4}i', bytes.fromhex(points.replace(' ', '')))
                loops.append(list(zip(values[0::2], values[1::2])))
        result.append(loops)
    return result


def inside(loops, x, y):
    """Even-odd rule over all loops of a sector."""
    count = 0
    for loop in loops:
        previous = loop[-1]
        for point in loop:
            (x1, y1), (x2, y2) = previous, point
            if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
                count += 1
            previous = point
    return count % 2 == 1


def entities(raw, names=RESOURCES):
    """(name, x, y, amount) of every listed entity."""
    out = []
    for name in names:
        key = bytes([len(name)]) + name.encode()
        for match in re.finditer(re.escape(key), raw):
            q = match.end()
            if q + 16 > len(raw):
                continue
            count, x, y, amount = struct.unpack_from('<Ifff', raw, q)
            if count == 1 and 0 < x < 200000 and 0 < y < 200000:
                out.append((name, x, y, amount))
    return out


def castles(info):
    root = ET.fromstring(info)
    return {int(p.findtext('PlayerId')): (float(p.findtext('CastlePos/X')), float(p.findtext('CastlePos/Y')))
            for p in root.iter('Player') if p.findtext('CastlePos/X')}


def analyse(archive, map_name):
    base = f'Maps/Skirmish/{map_name}/'
    polygons = sectors(archive.read(base + 'SectorData.xml'))
    found = entities(archive.read(base + 'MapData.bin.gz'))
    homes = castles(archive.read(base + 'Info.xml'))

    def sector_of(x, y):
        cx, cy = x / CELL, y / CELL
        for index, loops in enumerate(polygons):
            if loops and inside(loops, cx, cy):
                return index
        return None

    per = collections.defaultdict(lambda: collections.defaultdict(lambda: [0, 0.0]))
    for name, x, y, amount in found:
        sector = sector_of(x, y)
        entry = per[sector][name]
        entry[0] += 1
        entry[1] += amount
    return {
        'map': map_name,
        'castle_sector': {player: sector_of(*pos) for player, pos in homes.items()},
        'sectors': {str(sector): {name: {'count': c, 'amount': round(a)} for name, (c, a) in kinds.items()}
                    for sector, kinds in sorted(per.items(), key=lambda kv: (kv[0] is None, kv[0]))},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('maps_bba', type=Path)
    parser.add_argument('maps', nargs='+')
    parser.add_argument('--json', type=Path)
    args = parser.parse_args()
    stream = args.maps_bba.open('rb')
    mapped = mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ)  # stays mapped until the process ends
    archive = Archive(memoryview(mapped).toreadonly(), copy=False)
    results = [analyse(archive, name) for name in args.maps]
    for result in results:
        print(f"== {result['map']}  castles -> sector {result['castle_sector']}")
        for sector, kinds in result['sectors'].items():
            stone = kinds.get('StonePile', {'count': 0, 'amount': 0})
            print(f"  sector {sector:>4}: stone piles {stone['count']:3d} (amount {stone['amount']:6d})  "
                  + ', '.join(f"{k} {v['count']}" for k, v in kinds.items() if k != 'StonePile'))
    if args.json:
        args.json.write_text(json.dumps(results, indent=1), encoding='utf-8')


if __name__ == '__main__':
    main()
