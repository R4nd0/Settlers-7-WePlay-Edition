r"""Enlarge game textures on the player's PC and judge the result (docs/REMASTER-ASSETS.md).

    python tools/remaster/assets_generate.py export --weights x2plus.pth --output work/gen/models/x2plus.onnx
    python tools/remaster/assets_generate.py score --archives <BBA folder> --inventory work/assets/inventory --models work/gen/models --output work/gen/score-01
    python tools/remaster/assets_generate.py samples ... (same arguments; side-by-side pictures of chosen classes)

The archives hold 2x masters of some shipped textures. `score` enlarges the
shipped file and compares it with that master, so a generator is judged by
what the artists really painted, not by how sharp it looks. Runs with numpy,
Pillow and onnxruntime(-directml); `export` also needs torch and spandrel.
Pictures stay below work/.
"""
import argparse
import io
import json
import sys
import time
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / 'lan')]
ROOT = HERE.parents[1]
TILE, PAD = 256, 16


def resize(image, size, method='lanczos', wrap=True):
    """float HxWxC in 0..1; wrapping keeps tiling edges."""
    from PIL import Image
    height, width = image.shape[:2]
    pad = 16 if wrap else 0
    padded = np.pad(image, ((pad, pad), (pad, pad), (0, 0)), 'wrap') if pad else image
    fx, fy = size[0] / width, size[1] / height
    out = [np.asarray(Image.fromarray(padded[..., c].astype(np.float32)).resize((round(padded.shape[1] * fx), round(padded.shape[0] * fy)), getattr(Image, method.upper()))) for c in range(image.shape[2])]
    out = np.stack(out, -1)
    x, y = round(pad * fx), round(pad * fy)
    return out[y:y + size[1], x:x + size[0]]


def halve(image):
    """Box filter: what one mip level keeps."""
    h, w, c = image.shape
    return image.reshape(h // 2, 2, w // 2, 2, c).mean((1, 3))


class Model:
    """One ONNX enlarger, run in wrapped tiles so that tiling textures stay seamless."""
    def __init__(self, path, provider='DmlExecutionProvider'):
        import onnxruntime
        options = onnxruntime.SessionOptions()
        options.log_severity_level = 3
        self.session = onnxruntime.InferenceSession(str(path), options, providers=[provider, 'CPUExecutionProvider'])
        self.name, self.provider = Path(path).stem, self.session.get_providers()[0]
        self.input = self.session.get_inputs()[0].name
        size = TILE + 2 * PAD
        self.scale = self.session.run(None, {self.input: np.zeros((1, 3, size, size), np.float32)})[0].shape[2] // size

    def __call__(self, rgb):
        height, width = rgb.shape[:2]
        s, out = self.scale, np.empty((height * self.scale, width * self.scale, 3), np.float32)
        rows, columns = np.arange(-PAD, TILE + PAD), np.arange(-PAD, TILE + PAD)
        for y in range(0, height, TILE):
            for x in range(0, width, TILE):
                tile = rgb[np.ix_((rows + y) % height, (columns + x) % width)]
                result = self.session.run(None, {self.input: tile.transpose(2, 0, 1)[None].astype(np.float32)})[0][0].transpose(1, 2, 0)
                part = result[PAD * s:(PAD + TILE) * s, PAD * s:(PAD + TILE) * s]
                target = out[y * s:(y + TILE) * s, x * s:(x + TILE) * s]
                target[:] = part[:target.shape[0], :target.shape[1]]
        return np.clip(out, 0, 1)


def double(rgb, model):
    """2x: the model's result, or its 4x result halved."""
    result = model(rgb)
    while result.shape[0] > 2 * rgb.shape[0]:
        result = halve(result)
    # The mean colour of every source texel stays what the artists painted.
    return np.clip(result + resize(rgb - halve(result), (result.shape[1], result.shape[0]), 'bilinear'), 0, 1)


def fill(rgba, limit=.02):
    """Colours below invisible texels: spread from visible neighbours, else edges get dark or bright seams."""
    rgb, weight = rgba[..., :3].copy(), (rgba[..., 3:] > limit).astype(np.float32)
    if weight.min() == 1 or weight.max() == 0:
        return rgb
    levels, colour, w = [], rgb * weight, weight
    while min(colour.shape[:2]) >= 2 and not colour.shape[0] % 2 and not colour.shape[1] % 2:
        levels.append((colour, w))
        colour, w = halve(colour), halve(w)
    below = colour / np.maximum(w, 1e-6)
    for colour, w in reversed(levels):
        below = below.repeat(2, 0).repeat(2, 1)
        below = np.where(w > 0, colour / np.maximum(w, 1e-6), below)
    return np.where(weight > 0, rgb, below)


def normals(stored):
    """Unit vectors of a DXT5nm picture (x in alpha, y in green)."""
    xy = np.stack([stored[..., 3], stored[..., 1]], -1) * 2 - 1
    return np.concatenate([xy, np.sqrt(np.clip(1 - (xy ** 2).sum(-1, keepdims=True), 0, 1))], -1)


def compare(result, truth, base):
    """How a 2x result relates to the real master.

    match: correlation of the added fine detail with the real fine detail.
    energy: its strength relative to the real one (1 = same).
    gain: error removed relative to plain enlargement (negative = worse).
    """
    added, real = result - base, truth - base
    error, plain = np.sqrt(((result - truth) ** 2).mean()), np.sqrt((real ** 2).mean())
    a, r = added - added.mean(), real - real.mean()
    return dict(rmse=round(float(error) * 255, 2), plain_rmse=round(float(plain) * 255, 2), gain=round(float(1 - error / plain), 3),
                match=round(float((a * r).sum() / np.sqrt((a ** 2).sum() * (r ** 2).sum() + 1e-12)), 3), energy=round(float(np.sqrt((a ** 2).mean() / (r ** 2).mean())), 2))


def load(source, name):
    import assets_inventory as inventory
    return np.asarray(inventory.picture(source.read(name)).convert('RGBA'), np.float32) / 255


def pairs(inventory_folder):
    """(texture, shipped file, master file) with a true 2x master of the same picture."""
    import assets_inventory as inventory
    data = json.loads((inventory_folder / 'inventory.private.json').read_text())
    for row in json.loads((inventory_folder / 'masters.private.json').read_text()):
        low, high = inventory.top(data[row['base']]), inventory.top(data[row['master']])
        if high['width'] == 2 * low['width'] and high['height'] == 2 * low['height'] and row['layout_error'] < 12:
            yield row['base'], data[row['base']]['role'], low['name'], high['name']


def score(args):
    import assets_inventory as inventory
    from PIL import Image
    source = inventory.Source(args.archives / 'Gfx.bba')
    models = [Model(p) for p in sorted(args.models.glob('*.onnx'))]
    rows, times = [], {m.name: [] for m in models}
    for base, role, low_name, high_name in pairs(args.inventory):
        if role == 'other' or args.only and not any(o in base for o in args.only):
            continue
        low, high = load(source, low_name), load(source, high_name)
        if role == 'normal':
            low, high = normals(low) / 2 + .5, normals(high) / 2 + .5
        else:
            low, high = low[..., :3], high[..., :3]
        # The shipped file may differ in brightness: judge detail against the same large shapes.
        high = high + resize(low - halve(high), high.shape[1::-1], 'bilinear')
        plain = resize(low, high.shape[1::-1], 'bicubic')
        results = dict(lanczos=resize(low, high.shape[1::-1]))
        for model in models:
            started = time.perf_counter()
            results[model.name] = double(low, model)
            times[model.name].append(time.perf_counter() - started)
        row = dict(texture=base, role=role, size=low.shape[1], **{n: compare(r, high, plain) for n, r in results.items()})
        rows.append(row)
        # The liveliest 192 texel square, 2x zoomed: shipped, results, master.
        step = 192
        activity = {(y, x): float(np.abs(high - plain)[y:y + step, x:x + step].mean()) for y in range(0, high.shape[0] - step, step // 2) for x in range(0, high.shape[1] - step, step // 2)}
        y, x = max(activity, key=activity.get)
        strip = np.concatenate([p[y:y + step, x:x + step] for p in (plain, *results.values(), high)], 1)
        Image.fromarray((np.clip(strip, 0, 1) * 255).astype(np.uint8)).resize((strip.shape[1] * 2, step * 2), Image.NEAREST).save(args.output / f"{base.rsplit('/', 1)[-1]}.png")
    source.close()
    summary = {}
    for role in sorted({r['role'] for r in rows}):
        part = [r for r in rows if r['role'] == role]
        summary[role] = dict(count=len(part), **{n: {k: round(float(np.median([r[n][k] for r in part])), 3) for k in ('gain', 'match', 'energy')} for n in ['lanczos', *times]})
    result = dict(order=['bicubic', 'lanczos', *times, 'master'], provider={m.name: m.provider for m in models}, seconds_per_mebitexel_in={n: round(float(np.median(t)), 2) for n, t in times.items()}, summary=summary, rows=rows)
    (args.output / 'score.json').write_text(json.dumps(result, indent=1))
    print(json.dumps({k: v for k, v in result.items() if k != 'rows'}, indent=1))


def samples(args):
    import assets_inventory as inventory
    from PIL import Image
    data = json.loads((args.inventory / 'inventory.private.json').read_text())
    source = inventory.Source(args.archives / 'Gfx.bba')
    models = [Model(p) for p in sorted(args.models.glob('*.onnx'))]
    for base in args.only:
        entry = data[base]
        low = load(source, inventory.top(entry)['name'])
        if entry['role'] == 'normal':
            colour, alpha = normals(low) / 2 + .5, None
        elif entry['kind'] == 'vegetation':
            colour, alpha = fill(low), low[..., 3:]
        else:  # elsewhere alpha is a gloss mask, not transparency
            colour, alpha = low[..., :3], None
        size = (2 * low.shape[1], 2 * low.shape[0])
        results = [resize(colour, size, 'bicubic'), *[double(colour, m) for m in models]]
        if alpha is not None and alpha.min() < .5:
            cover = resize(alpha, size)
            results = [r * cover + np.array([1, 0, 1]) * (1 - cover) for r in results]
        step = min(256, *size)
        plain = results[0]
        activity = {(y, x): float(np.abs(results[-1] - plain)[y:y + step, x:x + step].mean()) for y in range(0, size[1] - step + 1, step // 2) for x in range(0, size[0] - step + 1, step // 2)}
        y, x = max(activity, key=activity.get)
        strip = np.concatenate([p[y:y + step, x:x + step] for p in results], 1)
        Image.fromarray((np.clip(strip, 0, 1) * 255).astype(np.uint8)).resize((strip.shape[1] * 2, strip.shape[0] * 2), Image.NEAREST).save(args.output / f"{base.rsplit('/', 1)[-1]}.png")
        # Seam check: difference across the wrap edge against the inner average.
        for name, r in zip(['bicubic', *[m.name for m in models]], results):
            edge = np.abs(r[:, 0] - r[:, -1]).mean() / (np.abs(np.diff(r, axis=1)).mean() + 1e-6)
            print(f"{base.rsplit('/', 1)[-1]:32} {name:14} wrap edge {edge:6.2f}x inner step")
    source.close()


def usable(shipped, large, low, high):
    """A master replaces a shipped file only if it is the same picture in the same block format.

    Some masters are another version (one tent) or carry masks the game zeroed;
    the coarse colours tell them apart.
    """
    from PIL import Image
    coarse = [np.asarray(i.convert('RGBA').resize((32, 32), Image.BOX), np.float32) for i in (low, high)]
    return shipped['format'] == large['format'] and shipped['format'] in ('DXT1', 'DXT5') and float(np.abs(coarse[0] - coarse[1]).mean((0, 1)).max()) < 2


def masters(args):
    """Pack of the unused HighRes masters: level 0 stays bit for bit, texconv makes the missing mips."""
    import subprocess
    import tempfile

    import assets_formats as formats
    import assets_inventory as inventory
    import assets_pack as packs
    data = json.loads((args.inventory / 'inventory.private.json').read_text())
    source = inventory.Source(args.archives / 'Gfx.bba')
    started, taken, refused, total = time.perf_counter(), {}, [], 0
    with tempfile.TemporaryDirectory(dir=args.output) as folder, packs.Writer(args.output) as pack:
        (Path(folder) / 'out').mkdir()  # texconv does not create it
        for row in json.loads((args.inventory / 'masters.private.json').read_text()):
            shipped, large = inventory.top(data[row['base']]), inventory.top(data[row['master']])
            raw = source.read(large['name'])
            if not data[row['base']]['used'] or not usable(shipped, large, inventory.picture(source.read(shipped['name'])), inventory.picture(raw)):
                refused.append(row['base'])
                continue
            info, count = formats.dds(raw), packs.levels(large['format'], large['width'], large['height'])
            chain = raw[128:]
            if info['levels'] != count:
                (Path(folder) / 'in.dds').write_bytes(raw)
                subprocess.run([str(args.texconv), '-nologo', '-y', '-m', '0', '-f', dict(DXT1='BC1_UNORM', DXT5='BC3_UNORM')[large['format']], '-if', 'BOX', '-wrap', '-o', str(Path(folder) / 'out'),
                                str(Path(folder) / 'in.dds')], check=True, capture_output=True, timeout=120)
                made = (Path(folder) / 'out/in.dds').read_bytes()
                size = info['sizes'][0]
                chain = raw[128:128 + size] + made[-sum(packs.level_bytes(large['format'], max(1, large['width'] >> n), max(1, large['height'] >> n)) for n in range(1, count)):]
            pack.add(shipped['identity'], large['format'], large['width'], large['height'], count, chain)
            total += len(chain)
            group = f"{data[row['base']]['kind']}/{data[row['base']]['role']}"
            taken[group] = taken.get(group, 0) + 1
    source.close()
    result = dict(textures=taken, refused=refused, mib=round(total / 1048576, 1), seconds=round(time.perf_counter() - started, 1), verified=len(packs.read(args.output)))
    (args.output / 'pack.private.json').write_text(json.dumps(result, indent=1))
    print(json.dumps(result, indent=1))


def derived(diffuse):
    """Common guesses from a colour picture: slope as if brightness were height, gloss from brightness or from fine grain."""
    grey = diffuse @ np.array([.299, .587, .114], np.float32)
    blur = lambda a: resize(resize(a[..., None], (a.shape[1] // 8, a.shape[0] // 8), 'box', False), (a.shape[1], a.shape[0]), 'bilinear', False)[..., 0]
    grain = np.sqrt(np.maximum(blur(grey ** 2) - blur(grey) ** 2, 0))
    return dict(x=np.roll(grey, 1, 1) - np.roll(grey, -1, 1), y=np.roll(grey, 1, 0) - np.roll(grey, -1, 0), bright=grey, grain=-grain)


def derive(args):
    """Correlation of maps guessed from the diffuse texture with the maps the artists made."""
    import assets_inventory as inventory
    data = json.loads((args.inventory / 'inventory.private.json').read_text())
    source, rows = inventory.Source(args.archives / 'Gfx.bba'), {}
    link = lambda a, b: float(np.corrcoef(a.ravel(), b.ravel())[0, 1]) if a.std() > 1e-4 and b.std() > 1e-4 else None
    for base, entry in data.items():
        if entry['role'] != 'diffuse' or not entry['used'] or '/highres/' in base:
            continue
        files = [inventory.top(data[base[:-1] + r]) if base[:-1] + r in data else None for r in 'nm']
        top = inventory.top(entry)
        if min(top['width'], top['height']) < 64 or not any(files):
            continue
        guess = derived(load(source, top['name'])[..., :3])
        for kind, file in zip(('normal', 'mask'), files):
            if not file or (file['width'], file['height']) != (top['width'], top['height']):
                continue
            real = load(source, file['name'])
            if kind == 'normal':
                values = dict(slope_x=link(guess['x'], real[..., 3]), slope_y=link(guess['y'], real[..., 1]))
            else:  # the mask's green channel holds the specular strength
                values = dict(gloss_from_brightness=link(guess['bright'], real[..., 1]), gloss_from_grain=link(guess['grain'], real[..., 1]))
            for name, value in values.items():
                if value is not None:
                    rows.setdefault(name, []).append(value)
    source.close()
    result = {n: dict(textures=len(v), **{q: round(float(np.quantile(v, f)), 2) for q, f in (('p10', .1), ('median', .5), ('p90', .9))}) for n, v in rows.items()}
    (args.output / 'derive.json').write_text(json.dumps(result, indent=1))
    print(json.dumps(result, indent=1))


def export(args):
    import spandrel
    import torch
    network = spandrel.ModelLoader(device='cpu').load_from_file(str(args.weights)).model.eval()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    size = TILE + 2 * PAD
    torch.onnx.export(network, (torch.zeros(1, 3, size, size),), str(args.output), input_names=['x'], output_names=['y'], opset_version=18, dynamo=False)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('export')
    one.add_argument('--weights', type=Path, required=True)
    one.add_argument('--output', type=Path, required=True)
    for name in ('score', 'samples'):
        one = commands.add_parser(name)
        for option in ('--archives', '--inventory', '--models', '--output'):
            one.add_argument(option, type=Path, required=True)
        one.add_argument('--only', action='append', default=[], help='texture (part of the name for score)')
    one = commands.add_parser('derive', help='score normal and gloss maps guessed from the diffuse texture')
    for option in ('--archives', '--inventory', '--output'):
        one.add_argument(option, type=Path, required=True)
    one = commands.add_parser('masters', help='build a texture pack from the unused masters of the same archive')
    for option in ('--archives', '--inventory', '--texconv', '--output'):
        one.add_argument(option, type=Path, required=True)
    args = parser.parse_args(argv)
    if (ROOT / 'work').resolve() not in args.output.resolve().parents:
        parser.error('Use an output below work/.')
    if args.command != 'export':
        args.output.mkdir(parents=True, exist_ok=True)
    {'export': export, 'score': score, 'samples': samples, 'masters': masters, 'derive': derive}[args.command](args)
    return 0


if __name__ == '__main__':
    sys.exit(main())
