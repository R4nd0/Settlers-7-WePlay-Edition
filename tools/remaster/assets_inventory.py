r"""Texture inventory of the player's own game archives (docs/REMASTER-ASSETS.md).

    python tools/remaster/assets_inventory.py --archives <copy>/Base/BBA --output work/assets/inventory
        [--compare <gold copy>/Data/Base/BBA] [--executable <copy>/Base/Bin/Settlers7R.exe] [--detail] [--sheets]

Reads Gfx.bba and Shr.bba without changing them. The output folder must lie
below work/: inventory.private.json holds every texture, summary.json only
numbers, sheets/ pictures for the private review. --detail measures whether
the unused HighRes masters hold real detail; it needs Pillow, like --sheets.
"""
import argparse
import collections
import hashlib
import io
import json
import mmap
import re
import struct
import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1] / 'lan')]
import assets_formats as formats
import bba

ROOT = Path(__file__).resolve().parents[2]
MIB = 1048576
FOLDERS = dict(terrain='terrain', terraintest='terrain', buildings='buildings', units='units', animals='units', tools='units', trees='vegetation',
               vegetation='vegetation', clutter='vegetation', water='water', gui='ui', doodads='props', resources='props', decals='props',
               effects='effects', rain='effects', clouds='effects', noise='effects', dithering='effects', brushes='effects', particles='effects')
CHARACTERS = {'brother', 'father', 'novice', 'cannon', 'cavalier', 'general_1', 'merchant', 'merchant_lord', 'merchant_prince', 'musketeer', 'pikemen', 'miller'}
REFERENCE = re.compile(rb'(?i)textures[\\/][\x20-\x7e]{1,150}?\.(?:dds|tga|png|jpg)')
BARE = re.compile(rb'(?i)[\x21-\x7e][\x20-\x7e]{0,80}?\.(?:dds|tga)')  # SpeedTree files name textures without their folder
MATERIAL = re.compile(r'<Mesh>(.*?)</Mesh>', re.S)


def kind(base):
    """Texture class by the archive folder; loose files by name."""
    parts = base.split('/')
    if parts[0] == 'textures' and len(parts) > 2 or parts[0] == 'particles':
        return FOLDERS.get(parts[1] if parts[0] == 'textures' else 'particles', 'other')
    name = parts[-1]
    if name in CHARACTERS or name.startswith('tools'):
        return 'units'
    return 'water' if re.match('ocean|river|lava|entitywater|reflection', name) else 'other'


class Source:
    """One read-only archive; close() releases the mapping."""
    def __init__(self, path):
        self.stream = open(path, 'rb')
        self.map = mmap.mmap(self.stream.fileno(), 0, access=mmap.ACCESS_READ)
        self.archive = bba.Archive(self.map, copy=False)
        self.identity = hashlib.sha256(self.archive.header + self.archive.directory).hexdigest()

    def names(self, *suffixes):
        return [n for n, e in self.archive.entries.items() if e.values[4] != 256 and n.lower().endswith(suffixes)]

    def read(self, name):
        return self.archive.read(name)

    def close(self):
        self.archive = None
        self.map.close()
        self.stream.close()


def materials(text):
    """{texture base: {(shader, usage)}} of one *_mat.xml or TerrainMaterials.xml."""
    result = collections.defaultdict(set)
    for block in MATERIAL.findall(text) or re.findall(r'<Material>(.*?)</Material>', text, re.S):
        shaders = re.findall(r'<Category>(.*?)</Category>\s*<ShaderClass>(.*?)</ShaderClass>', block) or [('?', '?')]
        for usage, name in re.findall(r'<Usage>(.*?)</Usage>.*?<Name>(.*?)</Name>', block, re.S):
            if name.lower().endswith('.dds'):
                result[formats.family(name)[0]].add(('/'.join(shaders[-1]), usage))
    return result


def scan(directory, executable=None):
    """Every texture family with files, use, shaders and texel density."""
    families = collections.defaultdict(lambda: dict(files={}, shaders=set(), used=False, density=[]))
    identities, skipped, bare = {}, collections.Counter(), set()
    for label in ('Gfx.bba', 'Shr.bba'):
        source = Source(directory / label)
        identities[label] = source.identity
        for name in source.names('.dds'):
            data = source.read(name)
            try:
                info = formats.dds(data)
            except ValueError as error:
                skipped[str(error)] += 1
                continue
            base, level = formats.family(name)
            entry = families[base]['files']
            entry[level if level is not None else 'base'] = dict(
                archive=label, name=name, width=info['width'], height=info['height'], levels=info['levels'], format=info['format'],
                kind=info['kind'], bytes=info['data'], identity=formats.identity(info, data) if info['kind'] == '2d' else None)
        for name in source.names('.tga', '.png', '.jpg', '.psd'):
            data = source.read(name)
            skipped[Path(name).suffix.lower()] += 1
            if data[:8] == b'\x89PNG\r\n\x1a\n':
                width, height = struct.unpack_from('>2I', data, 16)
                skipped['png uncompressed MiB'] += width * height * 4 / MIB
        for name in source.names('.spt'):
            bare |= {formats.family(m.decode('latin1').replace('\\', '/').rsplit('/', 1)[-1])[0].rsplit('/', 1)[-1].rsplit('.', 1)[0] for m in BARE.findall(source.read(name))}
        for name in source.names('.s7m', '.xml', '.ini', '.lua'):
            data = source.read(name)
            for match in REFERENCE.findall(data):
                families[formats.family(match.decode('latin1'))[0]]['used'] = True
            if name.lower().endswith(('_mat.xml', 'terrainmaterials.xml')):
                for base, uses in materials(data.decode('utf-8', 'replace')).items():
                    families[base]['shaders'] |= uses
            if name.lower().endswith('.s7m'):
                parts = formats.model(data)
                skipped['models without a readable mesh'] += parts is None
                for texture, density, area in parts or ():
                    families[formats.family(texture)[0]]['density'].append((density, area))
        source.close()
    if executable:
        for match in REFERENCE.findall(Path(executable).read_bytes()):
            families[formats.family(match.decode('latin1'))[0]]['used'] = True
    for base in families:
        if base.rsplit('/', 1)[-1] in bare:
            families[base]['used'] = True
    return {b: f for b, f in families.items() if f['files']}, {b for b, f in families.items() if not f['files']}, identities, skipped


def top(entry):
    """The file the game shows closest to the camera."""
    levels = [k for k in entry['files'] if k != 'base']
    return entry['files'][max(levels) if levels else 'base']


def master(families, base):
    """The unused HighRes original of a streamed family, if any."""
    folder, _, name = base.rpartition('/')
    for candidate in (f'{folder}/highres/{name}_hr', f'{folder}/highres/{name}'):
        if candidate in families:
            return candidate
    return None


def median(values):
    """Area-weighted median of (value, weight)."""
    values = sorted(values)
    total, run = sum(w for _, w in values), 0
    for value, weight in values:
        run += weight
        if run >= total / 2:
            return value
    return None


def summarize(families):
    """Numbers per class and role only; no names, no picture data."""
    result = {}
    for base, entry in sorted(families.items()):
        group = 'masters' if '/highres/' in base else kind(base)
        row = result.setdefault(group, dict(families=0, used=0, files=0, streamed=0, roles={}, top_mib=0.0, top_used_mib=0.0, formats={}, sizes={}, normal_and_mask={},
                                            larger_masters=0, texels_per_metre=[]))
        best = top(entry)
        row['families'] += 1
        row['used'] += entry['used']
        row['files'] += len(entry['files'])
        row['streamed'] += len(entry['files']) > 1
        row['top_mib'] += best['bytes'] / MIB
        row['top_used_mib'] += best['bytes'] / MIB * entry['used']
        for key, value in (('roles', formats.role(base)), ('formats', best['format']), ('sizes', f"{best['width']}x{best['height']}")):
            row[key][value] = row[key].get(value, 0) + 1
        found = master(families, base)
        row['larger_masters'] += bool(found) and top(families[found])['width'] > best['width']
        if formats.role(base) == 'diffuse':
            key = ''.join(r for r in 'nm' if base[:-1] + r in families) or 'none'
            row['normal_and_mask'][key] = row['normal_and_mask'].get(key, 0) + 1
            if entry['density']:
                row['texels_per_metre'].append((median(entry['density']) * best['width'], max(a for _, a in entry['density'])))
    for row in result.values():
        values = sorted(v for v, _ in row['texels_per_metre'])
        row['texels_per_metre'] = dict(textures=len(values), p10=round(values[len(values) // 10]), median=round(values[len(values) // 2]),
                                       p90=round(values[len(values) * 9 // 10])) if values else None
        row['top_mib'], row['top_used_mib'] = round(row['top_mib'], 1), round(row['top_used_mib'], 1)
    return result


def picture(data):
    from PIL import Image
    image = Image.open(io.BytesIO(data))
    image.load()
    return image


def energy(image):
    """RMS of what a 2x reduction loses: near zero for an enlarged picture."""
    import numpy as np
    from PIL import Image
    small = image.resize((image.width // 2, image.height // 2), Image.BOX).resize(image.size, Image.BICUBIC)
    a, b = np.asarray(image, np.float32), np.asarray(small, np.float32)
    return float(np.sqrt(((a - b) ** 2).mean()))


def detail(families, directory):
    """Do larger masters hold more detail than the shipped top level?"""
    from PIL import Image
    source, rows = Source(directory / 'Gfx.bba'), []
    for base, entry in sorted(families.items()):
        found = master(families, base)
        best = top(entry)
        if not found or best['kind'] != '2d':
            continue
        large = top(families[found])
        if large['width'] <= best['width']:
            continue
        rgb = (lambda i: Image.merge('RGB', (i.getchannel('G'), i.getchannel('A'), i.getchannel('G')))) if formats.role(base) == 'normal' else lambda i: i.convert('RGB')
        high, low = rgb(picture(source.read(large['name'])).convert('RGBA')), rgb(picture(source.read(best['name'])).convert('RGBA'))
        import numpy as np
        back = high.resize(low.size, Image.BOX)
        difference = np.asarray(back, np.float32) - np.asarray(low, np.float32)
        rows.append(dict(base=base, master=found, factor=large['width'] / best['width'], lost_detail=round(energy(high), 2), shipped_detail=round(energy(low), 2),
                         layout_error=round(float(np.sqrt((difference ** 2).mean())), 2)))
    source.close()
    return rows


def sheets(families, directory, output, columns=8, cell=256):
    """Contact sheets per class: name, size, format; private review only."""
    from PIL import Image, ImageDraw
    output.mkdir(exist_ok=True)
    sources = {}
    groups = collections.defaultdict(list)
    for base, entry in sorted(families.items()):
        if '/highres/' not in base and entry['used']:
            groups[f"{kind(base)}-{formats.role(base)}"].append((base, top(entry)))
    for group, rows in groups.items():
        for page in range(0, len(rows), columns * 6):
            part = rows[page:page + columns * 6]
            sheet = Image.new('RGB', (columns * cell, -(-len(part) // columns) * (cell + 24)), (24, 24, 24))
            pen = ImageDraw.Draw(sheet)
            for index, (base, file) in enumerate(part):
                source = sources.setdefault(file['archive'], None) or Source(directory / file['archive'])
                sources[file['archive']] = source
                x, y = index % columns * cell, index // columns * (cell + 24)
                try:
                    image = picture(source.read(file['name'])).convert('RGB')
                    image.thumbnail((cell, cell))
                    sheet.paste(image, (x, y))
                except Exception as error:
                    pen.text((x + 4, y + 4), type(error).__name__, (255, 90, 90))
                pen.text((x + 2, y + cell), f"{base.rsplit('/', 1)[-1][:38]}\n{file['width']}x{file['height']} {file['format']} mips {file['levels']}", (230, 230, 230))
            sheet.save(output / f'{group}-{page // (columns * 6) + 1:02}.jpg', quality=88)
    for source in sources.values():
        source.close()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--archives', type=Path, required=True, help='folder with Gfx.bba and Shr.bba')
    parser.add_argument('--compare', type=Path, help='same folder of another edition')
    parser.add_argument('--executable', type=Path)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--detail', action='store_true')
    parser.add_argument('--sheets', action='store_true')
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('The output holds game data; use a folder below work/.')
    output.mkdir(parents=True, exist_ok=True)
    families, missing, identities, skipped = scan(args.archives, args.executable)
    summary = dict(format='s7-asset-inventory-v1', archives=identities, skipped={k: round(v, 1) for k, v in skipped.items()}, referenced_but_missing=len(missing), classes=summarize(families))
    shaders = collections.defaultdict(lambda: collections.Counter())
    for entry in families.values():
        for shader, usage in entry['shaders']:
            shaders[shader][usage] += 1
    summary['shaders'] = {k: dict(v) for k, v in sorted(shaders.items())}
    if args.compare:
        other, _, other_identities, _ = scan(args.compare)
        flat = lambda f: {v['name'].lower(): (v['identity'], v['bytes']) for e in f.values() for v in e['files'].values()}
        a, b = flat(families), flat(other)
        summary['compare'] = dict(archives=other_identities, only_here=len(a.keys() - b.keys()), only_there=len(b.keys() - a.keys()), different=sum(a[k] != b[k] for k in a.keys() & b.keys()))
    if args.detail:
        rows = detail(families, args.archives)
        (output / 'masters.private.json').write_text(json.dumps(rows, indent=1))
        groups = collections.defaultdict(list)
        for row in rows:
            groups[f"{kind(row['base'])}/{formats.role(row['base'])}"].append(row)
        summary['masters'] = {k: dict(count=len(v), **{f: round(sorted(r[f] for r in v)[len(v) // 2], 2) for f in ('factor', 'lost_detail', 'shipped_detail', 'layout_error')},
                                      layout_differs=sum(r['layout_error'] > 20 for r in v)) for k, v in sorted(groups.items())}
    if args.sheets:
        sheets(families, args.archives, output / 'sheets')
    plain = {b: dict(kind=kind(b), role=formats.role(b), used=e['used'], shaders=sorted(map(list, e['shaders'])), files={str(k): v for k, v in e['files'].items()},
                     uv_per_metre=median(e['density']) if e['density'] else None, master=master(families, b)) for b, e in sorted(families.items())}
    (output / 'inventory.private.json').write_text(json.dumps(plain, indent=1))
    (output / 'summary.json').write_text(json.dumps(summary, indent=1))
    for name, row in summary['classes'].items():
        print(f"{name:11} families {row['families']:4} used {row['used']:4} files {row['files']:5} top level {row['top_mib']:7.1f} MiB (used {row['top_used_mib']:7.1f})"
              f" larger masters {row['larger_masters']:3} texels/m {row['texels_per_metre']}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
