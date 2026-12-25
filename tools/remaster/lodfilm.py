r"""What changes in the picture although only the camera moves (docs/REMASTER-LOD.md).

    python tools/remaster/lodfilm.py payload --payload <On12 payload> --output work/lod/<fresh>
    python tools/remaster/lease.py run --holder <name> -- python tools/remaster/lodfilm.py film
        --payload work/lod/<fresh>/payload --marker work/lod/<fresh>/marker --output work/lod/<film> [--detail 5] [--paths pan,zoom,turn,far]
    python tools/remaster/lodfilm.py measure --film work/lod/<film>
    python tools/remaster/lodfilm.py missing --film work/lod/<film> [--original work/lod/<the same film with all switches off>]

film: one start of the test copy, one save, simulation paused. The camera goes along fixed
paths and stops at every step until the picture has settled; each stop keeps the picture,
the depth and the class of the program that drew each pixel
(lab host of coverage_marker.h). A stop has no jitter and no history, so what differs
between two stops is a change of what is drawn and not noise.
measure: every pixel of a stop is carried by its depth into the stop before and after it.
A pop is a connected patch that this does not explain:
  vanish/appear   the surface is gone and what lies behind it is seen, or the reverse
  look            the surface is there but its colour differs by more than its surroundings allow
Pops per metre of camera path by class, and changed share of the visible area by distance: a
front that runs with the camera is a peak in that profile.
missing: the second gate. "measure" is content with things that are never drawn, so this counts, at every stop, what the
original shows and the film does not, by class; without --original against the stop with everything drawn (film --all).
Pictures and depth are game data: keep them below work/.
"""
import argparse
import contextlib
import concurrent.futures as futures
import ctypes as c
import json
import mmap
import shutil
import struct
import sys
import time
from ctypes import wintypes as w
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster'), str(ROOT / 'tools/lan'), str(ROOT / 'tools/installer'), str(ROOT / 'native')]

SIZE = 1920, 1080
# Colours far apart, so that the grading of the game leaves them distinct.
CLASSES = (
    ('tree billboards', (255, 0, 0), r'SpeedTree\.VerticalBillboard'),
    ('tree parts in transition', (255, 128, 0), r'SpeedTree\.BB'),
    ('tree branches', (120, 60, 0), r'SpeedTree\.Branch'),
    ('tree leaves', (0, 128, 0), r'SpeedTree\.'),
    ('grass', (128, 255, 0), r'Clutter\.(Grass|DiffuseGrass)'),
    ('small things', (0, 255, 0), r'Clutter\.'),
    ('rock and mountains', (128, 128, 128), r'Cliff\.|Mountain\.'),
    ('ground', (128, 0, 128), r'Terrain\.'),
    ('roads and decals', (255, 255, 0), r'Decal\.|Entity\.\w*Decal'),
    ('water', (0, 0, 255), r'Water\.|Entity\.Water'),
    ('people and moving models', (255, 0, 255), r'Entity\.\w*Skinning|Entity\.Skin'),
    ('models', (0, 255, 255), r'Entity\.'),
    ('sky', (0, 0, 0), r'Sky\.'),
    ('other', (255, 255, 255), r''),
)
PATHS = {  # start and end pose, stops
    'pan': ((66000, 82000, 7200, 66000, 87000, 4000), (66000, 88000, 7200, 66000, 93000, 4000), 21),
    'zoom': ((66000, 85500, 7200, 66000, 90500, 4000), (66000, 62000, 26000, 66000, 88000, 4000), 21),
    'turn': ((66000, 85500, 7200, 66000, 90500, 4000), (66000, 85500, 7200, 69500, 88900, 4000), 13),
    'far': ((62000, 58000, 22000, 62000, 84000, 4000), (62000, 68000, 22000, 62000, 94000, 4000), 13),
}
RECORD_ALL = 8 + 4096 * 16 + 52  # Record::all in native/lod_dissolve.inc
# Per edition: operand of the native scale setter (native/visual_detail.inc, gold_visual.inc) and the renderer of models.
# Its lists: main (0x2000 places), then those of 0x800 and 0x400, then the animated ones. The same offsets in all three.
EDITIONS = {'4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f': (0x51178D, 0x137a020),   # Ubisoft History
            '8349ae6523dfb5c54feaaa61370ec65708d2cde6d1063c1c9cfbe030b2aab410': (0x510D2D, 0x1377110),   # Steam History
            '76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab': (0x5593CA, 0x10e6e2c)}   # Gold
MODEL_LISTS = 0x3fc, 0x10408, 0x10410, 0x10418, 0x10420, 0x10428, 0x10430, 0x10438, 0x10448, 0x10404


HOME = 66000, 90500, 4000  # the paths belong to a camera that looks here on save 69; on another map they start where it looks


def poses(name, home=HOME):
    if name == 'horizon':  # once around, looking out over the map
        x, y, z = home
        eight = [np.pi * n / 4 for n in range(8)]
        return [(x - 16000 * np.cos(a), y - 16000 * np.sin(a), z + 9000, x + 44000 * np.cos(a), y + 44000 * np.sin(a), z) for a in eight]
    first, last, count = PATHS['zoom' if name == 'gate' else name]
    count = 9 if name == 'gate' else count
    first, last = (tuple(v + home[n % 3] - HOME[n % 3] for n, v in enumerate(pose)) for pose in (first, last))
    return [tuple(a + (b - a) * n / (count - 1) for a, b in zip(first, last)) for n in range(count)]


class Scale:
    """The game's own LOD scale in one owned lab client, read only. The process is checked as for the pacing switch."""
    def __init__(self, case):
        from tools.graphics_lab import on12_background_pacing as pacing
        self.k = pacing.k
        owned = json.loads((Path(case) / 'owned.private.json').read_text())
        if owned['sha256'] not in EDITIONS:
            raise ValueError('This game is none of the three known editions.')
        operand, models = EDITIONS[owned['sha256']]
        self.handle = self.k.OpenProcess(0x0410, False, owned['pid'])
        pacing._need(self.handle)
        path, size = c.create_unicode_buffer(32768), w.DWORD(32768)
        pacing._need(self.k.QueryFullProcessImageNameW(self.handle, 0, path, c.byref(size)))
        modules, needed = (w.HMODULE * 1)(), w.DWORD()
        pacing._need(self.k.K32EnumProcessModules(self.handle, modules, c.sizeof(modules), c.byref(needed)))
        if Path(path.value) != Path(owned['path']):
            raise ValueError('Owned process identity mismatch.')
        self.read = lambda address, count: pacing._read(self.handle, address, count)
        base = modules[0] or 0
        # mul xmm0,[scale operand]; ... ; movss [scale],xmm0: found by its opcodes, as native/graphics_observation.cpp does.
        code = self.read(base + operand - 0x400000 - 4, 48)
        at = next((n for n in range(0, 40, 4) if code[n:n + 4] == b'\xf3\x0f\x11\x05'), None)
        if code[:4] != b'\xf3\x0f\x59\x05' or at is None:
            raise ValueError('The LOD setter differs from the verified image.')
        self.address = struct.unpack('<I', code[at + 4:at + 8])[0]
        self.models = base + models - 0x400000
        if not .3 < self.get() < 10:
            raise ValueError(f'Unexpected LOD scale {self.get()}')

    def get(self):
        return struct.unpack('<f', self.read(self.address, 4))[0]

    def lists(self):
        """How full the engine's lists of models are. A full list drops what comes last, without a dissolve."""
        at = struct.unpack('<I', self.read(self.models, 4))[0]
        most = [0] * len(MODEL_LISTS)
        for _ in range(12):  # the lists are filled anew in every picture
            most = [max(a, struct.unpack('<I', self.read(at + k, 4))[0]) for a, k in zip(most, MODEL_LISTS)]
            time.sleep(.004)
        return most


def quick(folder):
    """The lab host answers within two frames, and writes only what a film needs.
    The marker comes last, so that it also paints what the remaster replaces."""
    from coverage_picture import once
    changes = {
        'on12_spatial_hook_features.h': [('HookFeatures<MarkerFeature,', 'HookFeatures<'), ('UiFeature,', 'UiFeature,MarkerFeature,')],
        'on12_spatial_hook_lifecycle.h': [('presents % 10 == 0', 'presents % 2 == 0'), ('presents % 20 == 0', 'presents % 2 == 0')],
        'on12_spatial_hook_capture.h': [('    if(!surface)return E_POINTER;auto* native=context->NativeDevice();D3DSURFACE_DESC desc{};',
                                         '    if(!std::wcscmp(label,L"on12-scene-spatial-reference"))return S_OK;if(!surface)return E_POINTER;auto* native=context->NativeDevice();D3DSURFACE_DESC desc{};'),
                                        ('    reactive_ready_frame=reactive_pixels=reactive_bad_pixels=0;if(', '    reactive_ready_frame=reactive_pixels=reactive_bad_pixels=0;if(!automatic_capture_all||')],
        'on12_spatial_hook_frame.h': [('if(SUCCEEDED(read)&&!captured.empty()){', 'if(automatic_capture_all&&SUCCEEDED(read)&&!captured.empty()){')]}
    for name, pairs in changes.items():
        path = folder / 'native' / name
        text = path.read_text('utf-8')
        for old, new in pairs:
            text = once(text, old, new)
        if name == 'on12_spatial_hook_capture.h':
            text = once(text, 'On12Graphics::SceneCaptureBurst scene_burst;', 'On12Graphics::SceneCaptureBurst scene_burst;constexpr bool automatic_capture_all=false;')
        path.write_text(text, 'utf-8')


def make_payload(args):
    import assets_inventory
    import coverage
    import coverage_picture
    args.output.mkdir(parents=True)
    coverage.CLASSES, coverage.HIDDEN = CLASSES, __import__('re').compile(coverage.HIDDEN.pattern.replace('Sky\\.Cloud(?!Dome)|', ''))
    source = assets_inventory.Source(args.archive / 'Gfx.bba')
    try:
        rows = coverage.survey(source, {})  # no part counts as replaced: every program shows its class
    finally:
        source.close()
    (args.output / 'marker').mkdir()
    (args.output / 'marker/marker.bin').write_bytes(coverage.marker(rows))
    pin = coverage_picture.payload(args.payload, coverage_picture.host(args.output / 'source', quick), args.output / 'payload')
    print(pin)


@contextlib.contextmanager
def profile(root):
    """The game notes each map it opened in Profiles.xml; the file comes back byte for byte."""
    file = next((root / 'LocalData/ProfileRoot').glob('*/Profiles.xml'))
    own = file.read_bytes()
    try:
        yield
    finally:
        if file.read_bytes() != own:
            file.write_bytes(own)
            print('Profiles.xml restored', flush=True)


@contextlib.contextmanager
def options(root, quality):
    """The copy's own Options.ini with every quality level set; the file comes back byte for byte."""
    file = next((root / 'LocalData/ProfileRoot').glob('*/Options.ini'))
    before = file.read_bytes()
    names = ('ShaderQuality', 'TextureQuality', 'WaterQuality', 'ShadowQuality', 'ObjectQuality', 'ClutterQuality', 'DistanceCulling')
    lines = [line for line in before.decode('utf-8-sig').splitlines() if line.split('=')[0].strip() not in names]
    at = next(n for n, line in enumerate(lines) if line.strip().lower() == '[quality]') + 1
    try:
        file.write_text('\n'.join(lines[:at] + [f'{name} = {quality}' for name in names] + lines[at:]) + '\n', 'utf-8')
        yield
    finally:
        file.write_bytes(before)


def campaign(game, name):
    """Open a campaign map, end its opening scene and pause it. Gives the place its camera looks at."""
    game.bridge.call(f'Network.SetGameMode(1) map.loadSetupMapConfig("Maps/Campaign/{name}") assert(MapSetup.IsValid(),"setup") Network.StartGame() state.restartWithSetupMapConfig() return true', 30)
    game._wait(lambda: game.call('return camera.bench == nil') and game.call('return state.currentMode == 4 and focalizer.created == true and Game.GetCurrentTurn() > 5'), 75, 'campaign map')
    time.sleep(1.5)
    game.call('if movie.isCreated() then if movie.suicide then movie.suicide() end if movie.isCreated() then movie.destroy() end end '
              'if conversation.isCreated() then conversation.destroy() end fader.cleanUp() tutorial.update=function() end takeMgr.update=function() end return 1')
    time.sleep(.5)
    import bench_session as bench
    turn = game.call(f'{bench.CAMERA} camera.bench.stop = Game.GetCurrentTurn() + 10 return camera.bench.stop')
    game.report.setdefault('worlds', []).append(dict(map=name, stop_turn=turn))
    place = game.query('local x, y, z = GUI.GetCamLookAt() return {x, y, z}')
    return tuple(place[str(n)] for n in (1, 2, 3))


def film(args):
    import bench_session as bench
    import on12_pipeline
    from PIL import Image
    import remaster_replay as replay
    out, began = args.output, time.monotonic()
    out.mkdir(parents=True)
    say = lambda *a: print(round(time.monotonic() - began, 1), *a, flush=True)
    config = dict(name=out.name, renderer='on12', payload=str(args.payload), manifest_sha256=bench.digest(args.payload / 'on12-payload.json'),
                  upscale='native', frame_limit=args.limit, frame_generation='off',
                  environment=dict(S7_EXTENDED_DETAIL=args.detail, S7_EXTENDED_SHADOW_RANGE=args.shadow_range, S7_ULTRA_SHADOWS=int(args.quality == 3)))
    case = args.work / 'remaster/lod' / out.name
    level = on12_pipeline.REMASTER[args.remaster] if args.remaster != 'off' else {}
    facts = dict(scale=None, stops=[], detail=args.detail, quality=args.quality)
    with profile(args.bundle), options(args.bundle, min(args.quality, 2)), bench.Session(args.bundle, args.work, case, config, SIZE) as game:
        for f in args.data.iterdir():
            shutil.copyfile(f, game.host / f.name)
        shutil.copyfile(args.marker / 'marker.bin', game.host / 'on12-marker.private.bin')
        home = HOME
        if args.map:
            home = campaign(game, args.map)
        else:
            game.load(69, 56440)
        game.wait_paused()
        game.hide_interface()
        game.wait_warm()
        for file, (value, _) in level.items():
            game.apply(config, {file: (file[5:-16] + '_sequence', value)})
        if level:  # clouds drift by the clock, not with the camera
            wanted = game.live()['remaster_sequence'] + 1
            bench.publish(game.host, 'on12-remaster.private.command', on12_pipeline.remaster_command(
                wanted, (args.passes or on12_pipeline.REMASTER_PASSES[args.remaster]) & ~4096, on12_pipeline.REMASTER_LOOK[args.remaster]))
            bench.wait_until(lambda: game.live()['remaster_sequence'] == wanted, 20, 'passes and look', poll=.03, abort=game.ended)
        if 'cards_ready' in game.live() and any('cards' in file and value for file, (value, _) in level.items()):  # new tree cards take over all at once, some 320 frames later
            bench.wait_until(lambda: game.live()['cards_ready'] == 1, 25, 'tree cards', abort=game.ended)
        if args.shadow:
            bench.command(game.host, 'on12-shadow.private.command', 'shadow_sequence', 1)
        if game.call('return game.updateHoverInfo ~= nil'):  # the game lights up what lies under the mouse
            game.call('game.updateHoverInfo = function() end return true')
        lod = Scale(case)
        facts['scale'] = lod.get()
        say('ready, LOD scale', facts['scale'])
        window = bench.window_of(game.start.pid)
        sequence, saving, pool = 1, [], futures.ThreadPoolExecutor(2)

        def burst():
            """One frame: picture, depth and what it was made from."""
            nonlocal sequence
            live = game.live()
            sequence = max(live.get('automatic_sequence', 0), live.get('scene_capture_sequence', 0), sequence) + 1
            bench.publish(game.host, 'on12-scene-capture.private.command', struct.pack('<5I', 20, 1, sequence, 2, 8))
            bench.wait_until(lambda: (lambda s: s.get('scene_capture_sequence') == sequence and s.get('scene_capture_remaining') == 0)(game.live()), 20, 'frames of a stop', poll=.015, abort=game.ended)
            names = sorted(game.host.glob(f'on12-scene-frame-{sequence}-*.private.json'), key=lambda f: int(f.name.split('-')[4].split('.')[0]))
            number = int(names[-1].name.split('-')[4].split('.')[0])
            plane = lambda kind: replay.plane(game.host / f'on12-{kind}-{sequence}-{number}.private.bin').copy()
            meta = json.loads(names[-1].read_text())
            return meta, plane, list(game.host.glob(f'on12-*-{sequence}-*.private.*'))

        def marked(value):
            wanted = game.live()['marker_sequence'] + 1
            bench.publish(game.host, 'on12-marker.private.command', struct.pack('<4I', 16, 1, wanted, value))
            bench.wait_until(lambda: game.live()['marker_sequence'] == wanted, 20, 'marker', poll=.015, abort=game.ended)

        def drop(files):
            for f in files:
                f.unlink()

        def capture(file):
            meta, plane, files = burst()
            keep = dict(picture=plane('scene-output')[..., 2::-1], depth=plane('scene-depth')[..., 0].astype(np.float32))
            drop(files)
            marked(1)
            time.sleep(.03)
            _, plane, files = burst()
            keep['marker'] = plane('scene-current-source')[..., 2::-1]
            drop(files)
            marked(0)
            saving.append(pool.submit(np.savez, out / file, **keep))
            return meta

        record = mmap.mmap(-1, RECORD_ALL + 4, tagname='WePlayLodRecord') if args.all else None  # S7_LOD_LAB=1, native/lod_dissolve.inc
        for name in args.paths.split(','):
            stops = poses(name, home)
            for n, pose in enumerate([stops[0]] + stops):  # the first stop twice: what changes without any movement
                if time.monotonic() - began > args.budget:
                    say('time is up at', name, n)
                    break
                game.still(pose)
                point = w.POINT()
                c.windll.user32.GetCursorPos(c.byref(point))
                c.windll.user32.ScreenToClient(w.HWND(window), c.byref(point))
                time.sleep(args.settle / 60)
                lists = lod.lists()
                meta = capture(f'{name}-{n:02}.npz')
                if record and n:
                    record[RECORD_ALL:RECORD_ALL + 4] = struct.pack('<I', 1)
                    time.sleep(.1)
                    capture(f'{name}-{n:02}-all.npz')
                    record[RECORD_ALL:RECORD_ALL + 4] = struct.pack('<I', 0)
                facts['stops'].append(dict(path=name, stop=n, lists=lists, pose=pose, mouse=(point.x, point.y), meta={k: meta[k] for k in ('camera', 'depth_scale', 'jitter', 'render_size')}))
            say(name, len(stops), 'stops, failure', game.live()['failure'])
            (out / 'film.json').write_text(json.dumps(facts))
        facts['live'] = {k: v for k, v in game.live().items() if isinstance(v, (int, float, str))}
        for job in saving:
            job.result()
    facts['session'] = {k: game.report.get(k) for k in ('exit_code', 'dxvk_restored', 'profile_changes')}
    (out / 'film.json').write_text(json.dumps(facts))
    say(facts['session'])


def world(meta, shape, depth):
    """World position of every pixel of a stop."""
    import remaster_replay as replay
    h, wide = shape
    eye, right, up, forward, ray = replay.camera(meta, wide, h)
    y, x = np.mgrid[0:h, 0:wide].astype(np.float32)
    x, y = x - meta['jitter'][0], y - meta['jitter'][1]
    ray_x, ray_y = ray[0] * x + ray[2], ray[1] * y + ray[3]
    return np.stack([eye[k] + (ray_x * right[k] + ray_y * up[k] + forward[k]) * depth for k in range(3)], -1), eye


def project(meta, shape, points):
    """Pixel and distance of world points in another stop."""
    h, wide = shape
    m = np.array(meta['camera'], np.float64).reshape(4, 4)
    clip = points @ m[:3] + m[3]
    with np.errstate(divide='ignore', invalid='ignore'):
        px = (clip[..., 0] / clip[..., 3] + 1) * wide / 2 + meta['jitter'][0]
        py = (1 - clip[..., 1] / clip[..., 3]) * h / 2 + meta['jitter'][1]
    return px, py, clip[..., 3]


def around(image, low):
    from scipy.ndimage import maximum_filter, minimum_filter
    size = (3, 3) + (1,) * (image.ndim - 2)
    return (minimum_filter if low else maximum_filter)(image, size)


def explain(a, b):
    """For every pixel of stop a: 0 explained by stop b, 1 its surface is gone in b, 2 it looks different, 3 not seen in b."""
    da, db = a['distance'], b['distance']
    points, _ = world(a['meta'], da.shape, da)
    px, py, d = project(b['meta'], da.shape, points)
    h, wide = da.shape
    inside = (px > 1.5) & (py > 1.5) & (px < wide - 2.5) & (py < h - 2.5) & (d > 0) & (da < a['far'])
    x, y = np.where(inside, px, 2).round().astype(int), np.where(inside, py, 2).round().astype(int)
    slack = d * .02 + 60
    nearest, farthest = b['near'][y, x], b['deep'][y, x]
    result = np.zeros(da.shape, np.uint8)
    result[~inside | (farthest < d - slack)] = 3  # behind something else now
    result[inside & (nearest > d + slack)] = 1
    seen = result == 0
    low, high = b['low'][y, x].astype(np.int16), b['high'][y, x].astype(np.int16)
    off = np.maximum(np.maximum(a['low'].astype(np.int16) - high, low - a['high'].astype(np.int16)), 0).max(-1)
    change = np.where(seen, off, 0)
    result[seen & (off > 12)] = 2
    return result, change, (x, y)


def load(film, stop):
    return load_file(film / f"{stop['path']}-{stop['stop']:02}.npz", stop)


def load_file(file, stop):
    data = np.load(file)
    meta = dict(stop['meta'])
    distance = data['depth'].astype(np.float32) * meta['depth_scale']
    picture = data['picture']
    colours = np.array([colour for _, colour, _ in CLASSES], np.int32)
    small = data['marker'].astype(np.int32)
    away = np.stack([((small - q) ** 2).sum(-1) for q in colours])
    kind = away.argmin(0).astype(np.uint8)
    return dict(meta=meta, distance=distance, picture=picture, near=around(distance, True), deep=around(distance, False), low=around(picture, True),
                high=around(picture, False), kind=kind, painted=away.min(0) < 900, far=meta['depth_scale'] * .98, stop=stop)


BINS = np.array([0, 20, 40, 60, 80, 100, 130, 160, 200, 250, 300, 370, 450, 550, 700, 900, 1200, 1600, 2500, 1e9]) * 100


def pair(a, b, least):
    """Patches between two neighbouring stops, seen from both sides."""
    from scipy.ndimage import find_objects, label, binary_opening
    names = [n for n, _, _ in CLASSES]
    patches, area, changed = [], np.zeros((len(names), len(BINS) - 1)), np.zeros((len(names), len(BINS) - 1))
    maps = []
    for one, other, gone in ((a, b, 'vanish'), (b, a, 'appear')):
        result, change, _ = explain(one, other)
        bad = (result == 1) | (result == 2)
        cell = np.digitize(one['distance'], BINS) - 1
        valid = (result != 3) & (one['distance'] < one['far'])
        mask = binary_opening(bad, np.ones((2, 2), bool))
        np.add.at(area, (one['kind'][valid], cell[valid]), 1)
        marks, count = label(mask, np.ones((3, 3), int))
        size = np.bincount(marks.ravel(), minlength=count + 1)
        good = size >= least
        good[0] = False
        kept = good[marks]
        np.add.at(changed, (one['kind'][kept], cell[kept]), 1)
        maps.append(kept)
        for n, box in enumerate(find_objects(marks), 1):
            if not good[n]:
                continue
            inside = marks[box] == n
            pixels = int(size[n])
            kinds = np.bincount(one['kind'][box][inside], minlength=len(names))
            surface = (result[box][inside] == 1).mean()
            mouse = one['stop'].get('mouse', (-1, -1))
            if box[1].start - 90 <= mouse[0] <= box[1].stop + 90 and box[0].start - 90 <= mouse[1] <= box[0].stop + 90 and 'models' in names[int(kinds.argmax())]:
                continue  # the game lights up what lies under the mouse
            if surface <= .5 and one is b:
                continue  # a changed look is counted once
            patches.append(dict(kind=names[int(kinds.argmax())], what=gone if surface > .5 else 'look', pixels=pixels, metres=round(float(np.median(one['distance'][box][inside])) / 100, 1),
                                levels=round(float(change[box][inside].mean()), 1), box=[box[1].start, box[0].start, box[1].stop, box[0].stop], side=0 if one is a else 1))
    return patches, area, changed, maps


def measure(args):
    from PIL import Image
    facts = json.loads((args.film / 'film.json').read_text())
    names = [n for n, _, _ in CLASSES]
    report = {}
    for path in dict.fromkeys(s['path'] for s in facts['stops']):
        stops = [s for s in facts['stops'] if s['path'] == path]
        total, area, changed, still, before = [], 0, 0, None, None
        worst = (0, None)
        for n, stop in enumerate(stops):
            now = load(args.film, stop)
            if before is not None:
                patches, one, two, maps = pair(before, now, args.least)
                if n == 1:
                    still = dict(patches=len(patches), pixels=sum(p['pixels'] for p in patches), share=(two.sum(0) / np.maximum(one.sum(0), 1)).round(5).tolist())
                else:
                    total += [dict(p, step=n - 1) for p in patches]
                    area, changed = area + one, changed + two
                    pixels = sum(p['pixels'] for p in patches)
                    if pixels > worst[0]:
                        shown = [np.where(m[..., None], np.array([255, 0, 0]), s['picture'] // 2).astype(np.uint8) for m, s in zip(maps, (before, now))]
                        worst = pixels, np.vstack([np.hstack([before['picture'], now['picture']]), np.hstack(shown)])
            before = now
        steps = len(stops) - 2
        far = np.linalg.norm(np.subtract(stops[-1]['pose'][:3], stops[1]['pose'][:3])) / 100
        kinds = {}
        for p in total:
            k = kinds.setdefault(p['kind'] + ', ' + p['what'], dict(patches=0, pixels=0, metres=[]))
            k['patches'] += 1
            k['pixels'] += p['pixels']
            k['metres'].append(p['metres'])
        for k in kinds.values():
            k['metres'] = [round(float(v), 0) for v in np.percentile(k['metres'], (10, 50, 90))]
        share = lambda a, b: [round(float(v), 4) if n > 3000 else None for v, n in zip(b / np.maximum(a, 1) * 100 / steps * 1, a)]
        report[path] = dict(steps=steps, path_metres=round(float(far), 1), standing=still, patches_per_step=round(len(total) / steps, 1), pixels_per_step=round(sum(p['pixels'] for p in total) / steps),
                            classes=dict(sorted(kinds.items(), key=lambda e: -e[1]['pixels'])), bins_metres=(BINS[:-1] / 100).tolist(),
                            changed_percent=[round(float(v), 3) if n > 3000 else None for v, n in zip(changed.sum(0) / np.maximum(area.sum(0), 1) * 100, area.sum(0))],
                            by_class={names[k]: [round(float(v), 2) if n > 3000 else None for v, n in zip(changed[k] / np.maximum(area[k], 1) * 100, area[k])] for k in range(len(names)) if area[k].sum() > 20000})
        (args.film / f'patches-{path}.json').write_text(json.dumps(total))
        if worst[1] is not None:
            Image.fromarray(worst[1]).resize((1920, 1080)).save(args.film / f'worst-{path}.jpg', quality=90)
        print(path, {k: v for k, v in report[path].items() if k in ('steps', 'path_metres', 'patches_per_step', 'pixels_per_step')}, 'standing', still['patches'], still['pixels'])
        for label, k in list(report[path]['classes'].items())[:12]:
            print(f"   {label:38} {k['patches'] / steps:7.1f} patches {k['pixels'] / steps:9.0f} pixels a step, metres {k['metres']}")
        print('   metres ', *(f'{v / 100:6.0f}' for v in BINS[:-1]))
        print('   changed', *('     -' if v is None else f'{v:6.2f}' for v in report[path]['changed_percent']), flush=True)
    (args.film / 'measure.json').write_text(json.dumps(report, indent=1))


THIN = 'roads and decals', 'grass'  # lie on the ground: the depth does not tell whether they are there
GROUND = 'ground', 'water', 'roads and decals', 'sky', 'not painted'  # differ with the fineness of the ground; coarse tiles of the original carry no marker


def missing(args):
    """What the original, or the stop with everything drawn, shows and the film does not: the same camera, pixel on pixel."""
    from PIL import Image
    from scipy.ndimage import binary_dilation, binary_opening, find_objects, label
    facts = json.loads((args.film / 'film.json').read_text())
    others = json.loads(((args.original or args.film) / 'film.json').read_text())
    names, report, tiles, totals = [n for n, _, _ in CLASSES], [], [], {}
    for stop in facts['stops']:
        if not stop['stop']:
            continue
        name = f"{stop['path']}-{stop['stop']:02}"
        if args.original:
            twin = next((s for s in others['stops'] if (s['path'], s['stop']) == (stop['path'], stop['stop'])), None)
            if twin is None or np.abs(np.subtract(twin['meta']['camera'], stop['meta']['camera'])).max() > 1:
                raise SystemExit(f'{name}: the cameras differ, these films are no pair')
        file = args.original / f'{name}.npz' if args.original else args.film / f'{name}-all.npz'
        now, full = load(args.film, stop), load_file(file, stop)
        gone = now['near'] > full['distance'] * 1.02 + 60
        for kind in THIN:  # the marker of a flame ('other') covers what lies behind it
            k = names.index(kind)
            gone |= (full['kind'] == k) & ~binary_dilation(now['kind'] == k, iterations=2) & (now['kind'] != names.index('other')) & (np.abs(now['distance'] - full['distance']) < full['distance'] * .02 + 60)
        # Small things far away stand nearer to the ground behind them than the depth can tell: by kind, where we show only ground.
        bare = np.isin(now['kind'], [names.index(k) for k in ('ground', 'water', 'roads and decals')]) & now['painted'] & full['painted']
        for k, kind in enumerate(names):
            if kind not in GROUND + THIN + ('other',):  # white: also ground without a marker
                gone |= (full['kind'] == k) & bare & ~binary_dilation(now['kind'] == k, iterations=2) & (now['distance'] > full['distance'] * .98 - 60)
        marks, count = label(binary_opening(gone, np.ones((2, 2), bool)), np.ones((3, 3), int))
        size = np.bincount(marks.ravel(), minlength=count + 1)
        for n, box in enumerate(find_objects(marks), 1):
            if size[n] < args.least:
                continue
            inside = marks[box] == n
            kind = names[int(np.bincount(full['kind'][box][inside]).argmax())] if full['painted'][box][inside].mean() > .5 else 'not painted'
            row = dict(stop=name, kind=kind, pixels=int(size[n]), metres=round(float(np.median(full['distance'][box][inside])) / 100), box=[box[1].start, box[0].start, box[1].stop, box[0].stop])
            report.append(row)
            k = totals.setdefault(kind, dict(patches=0, pixels=0, stops=set(), metres=[]))
            k['patches'] += 1
            k['pixels'] += row['pixels']
            k['stops'].add(name)
            k['metres'].append(row['metres'])
    if not any(s['stop'] for s in facts['stops']):
        raise SystemExit(f'{args.film.name} has no stops: nothing was compared')
    print(args.film.name, 'against', args.original.name if args.original else 'everything drawn', len([s for s in facts['stops'] if s['stop']]), 'stops')
    for kind, k in sorted(totals.items(), key=lambda e: -e[1]['pixels']):
        print(f"   {kind:26} {k['patches']:5} patches {k['pixels']:8} pixels at {len(k['stops'])} stops, metres {np.percentile(k['metres'], (10, 50, 90)).round().tolist()}")
    objects = sum(k['pixels'] for kind, k in totals.items() if kind not in GROUND)
    print('   objects missing:', objects, 'pixels', '- passed' if not objects else '- LOOK')
    suffix = 'original' if args.original else 'all'
    (args.film / f'missing-{suffix}.json').write_text(json.dumps(report))
    for row in sorted((r for r in report if args.kinds in r['kind']), key=lambda r: -r['pixels'])[:args.count]:
        x, y = (row['box'][0] + row['box'][2]) // 2, (row['box'][1] + row['box'][3]) // 2
        left, top = int(np.clip(x - 90, 0, SIZE[0] - 180)), int(np.clip(y - 90, 0, SIZE[1] - 180))
        file = args.original / f"{row['stop']}.npz" if args.original else args.film / f"{row['stop']}-all.npz"
        print('  ', row)
        tiles.append(np.hstack([np.load(f)['picture'][top:top + 180, left:left + 180] for f in (file, args.film / f"{row['stop']}.npz")]))
    if tiles:
        tiles += [np.zeros_like(tiles[0])] * (-len(tiles) % 4)
        Image.fromarray(np.vstack([np.hstack(tiles[n:n + 4]) for n in range(0, len(tiles), 4)])).save(args.film / f'missing-{suffix}.jpg', quality=92)


def pairs(args):
    """The largest patches of a measured path as one picture: the same place of the world before and after."""
    from PIL import Image, ImageDraw
    stops = [s for s in json.loads((args.film / 'film.json').read_text())['stops'] if s['path'] == args.path]
    patches = json.loads((args.film / f'patches-{args.path}.json').read_text())
    patches = sorted((q for q in patches if any(k in q['kind'] for k in args.kinds.split(','))), key=lambda q: -q['pixels'])
    tiles, used, margin, half = [], [], 200, 45
    for q in patches:
        n, x, y = q['step'], (q['box'][0] + q['box'][2]) / 2, (q['box'][1] + q['box'][3]) / 2
        if len(tiles) == args.count:
            break
        if any(u[0] == n and abs(u[1] - x) + abs(u[2] - y) < 2 * half for u in used):
            continue
        used.append((n, x, y))
        before, after = (np.load(args.film / f'{args.path}-{k:02}.npz') for k in (n, n + 1))
        high, wide = after['depth'].shape
        old, new = (np.array(stops[k]['meta']['camera'], float).reshape(4, 4) for k in (n, n + 1))
        at, away = (x / wide * 2 - 1, 1 - y / high * 2), float(after['depth'][int(y), int(x)]) * stops[n + 1]['meta']['depth_scale']
        rows = [new[:, 0] - at[0] * new[:, 3], new[:, 1] - at[1] * new[:, 3], new[:, 3]]
        place = np.linalg.solve([r[:3] for r in rows], [-rows[0][3], -rows[1][3], away - rows[2][3]])
        clip = np.append(place, 1) @ old
        tile = Image.new('RGB', (380, 190))
        for k, (data, u, v) in enumerate(((before, (clip[0] / clip[3] + 1) * wide / 2, (1 - clip[1] / clip[3]) * high / 2), (after, x, y))):
            picture = np.pad(data['picture'], ((margin, margin), (margin, margin), (0, 0)))
            left, top = (int(np.clip(round(value) - half, -margin, size + margin - 2 * half)) + margin for value, size in ((u, wide), (v, high)))
            tile.paste(Image.fromarray(picture[top:top + 2 * half, left:left + 2 * half]).resize((190, 190)), (190 * k, 0))
        ImageDraw.Draw(tile).text((2, 2), f"{q['kind'][:10]} {q['what']}, step {n}, {q['metres']:.0f} m, {q['pixels']}", fill=(255, 255, 0))
        tiles.append(tile)
    sheet = Image.new('RGB', (380 * 5, 190 * ((len(tiles) + 4) // 5)))
    for k, tile in enumerate(tiles):
        sheet.paste(tile, (k % 5 * 380, k // 5 * 190))
    sheet.save(args.film / f'pairs-{args.path}.jpg', quality=92)


def strips(args):
    """Places of the world with the largest patches, each in a row over consecutive stops: how the change looks in motion.
    With --other the same places of a second film stand below."""
    from PIL import Image, ImageDraw
    films = [args.film] + ([args.other] if args.other else [])
    stops = [[s for s in json.loads((f / 'film.json').read_text())['stops'] if s['path'] == args.path and s['stop']] for f in films]
    patches = [q for q in json.loads((args.film / f'patches-{args.path}.json').read_text()) if any(k in q['kind'] for k in args.kinds.split(','))]
    keep, places, tile = {}, [], 190
    frame = lambda f, n: keep.setdefault((f, n), dict(np.load(films[f] / f"{args.path}-{stops[f][n]['stop']:02}.npz")))
    for q in sorted(patches, key=lambda q: -q['pixels']):
        n, x, y = q['step'], (q['box'][0] + q['box'][2]) / 2, (q['box'][1] + q['box'][3]) / 2
        if len(places) == args.count or n >= len(stops[0]):
            break
        depth = frame(0, n)['depth']
        points, _ = world(stops[0][n]['meta'], depth.shape, depth * stops[0][n]['meta']['depth_scale'])
        place = points[int(y), int(x)]
        if all(np.linalg.norm(place - other[0]) > args.apart * 100 for other in places):
            places.append((place, n, q))
    sheet = Image.new('RGB', (tile * args.columns, (tile + 14) * len(places) * len(films)))
    draw = ImageDraw.Draw(sheet)
    for row, (place, n, q) in enumerate(places):
        high, wide = frame(0, n)['depth'].shape
        seen = [k for k in range(len(stops[0])) if (lambda x, y, d: d[0] > 0 and 0 < x[0] < wide and 0 < y[0] < high)(*project(stops[0][k]['meta'], (high, wide), place[None]))]
        first = int(np.clip(max(n - args.columns // 2, min(seen, default=0)), 0, max(len(stops[0]) - args.columns, 0)))
        for f in range(len(films)):
            top = (row * len(films) + f) * (tile + 14)
            draw.text((2, top + 1), f"{films[f].name}: {q['kind']} {q['what']}, change into stop {n + 1}, {q['metres']:.0f} m, {q['pixels']} pixels; stops {first + 1} to {first + args.columns}", fill=(255, 255, 0))
            for k in range(min(args.columns, len(stops[f]) - first)):
                picture = frame(f, first + k)['picture']
                x, y, d = project(stops[f][first + k]['meta'], picture.shape[:2], place[None])
                if d[0] <= 0:
                    continue
                half, x, y = args.size // 2, int(round(float(x[0]))), int(round(float(y[0])))
                sheet.paste(Image.fromarray(picture).crop((x - half, y - half, x + half, y + half)).resize((tile - 2, tile)), (k * tile, top + 14))
    out = args.film / f'strips-{args.path}{args.name}.png'
    sheet.save(out)
    print(out, len(places), 'places')


def main(argv=None):
    import lease
    work = lease.folder().parent
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('payload')
    p.add_argument('--payload', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--archive', type=Path, default=work / 'sg24/Base/BBA')
    p = sub.add_parser('film')
    p.add_argument('--payload', type=Path, required=True)
    p.add_argument('--marker', type=Path, required=True)
    p.add_argument('--output', type=Path, required=True)
    p.add_argument('--data', type=Path, required=True, help='folder with the data files of the remaster parts')
    p.add_argument('--detail', type=int, default=0, help='S7_EXTENDED_DETAIL, 0 to 5: 5 is +400 %%; the adapter of the copy must know the value, an old one ends the game at the start')
    p.add_argument('--shadow-range', type=int, default=0, help='S7_EXTENDED_SHADOW_RANGE, 0 to 5')
    p.add_argument('--shadow', action='store_true', help='with the cascades that meet softly')
    p.add_argument('--quality', type=int, default=2, choices=(0, 1, 2, 3), help='level of every quality option of the game; 3 is high with ultra shadows')
    p.add_argument('--map', help='a campaign map instead of save 69, e.g. c00_m07_Storm_over_the_Meadows')
    p.add_argument('--paths', default='pan,zoom,turn,far')
    p.add_argument('--remaster', default='full')
    p.add_argument('--passes', type=int, default=0, help='passes of on12-remaster in place of the level, as a sum of bits')
    p.add_argument('--all', action='store_true', help='every stop a second time with everything drawn; needs S7_LOD_LAB=1')
    p.add_argument('--settle', type=int, default=14, help='pictures at a stop before it is kept')
    p.add_argument('--limit', type=int, default=60)
    p.add_argument('--budget', type=float, default=108, help='seconds after which no new stop is filmed')
    p.add_argument('--work', type=Path, default=work)
    p.add_argument('--bundle', type=Path, default=work / 'sg24')
    p = sub.add_parser('measure')
    p.add_argument('--film', type=Path, required=True)
    p.add_argument('--least', type=int, default=24, help='pixels of the smallest patch')
    p = sub.add_parser('strips', help='the largest changes in motion order; needs measure first')
    p.add_argument('--film', type=Path, required=True)
    p.add_argument('--other', type=Path)
    p.add_argument('--path', default='zoom')
    p.add_argument('--kinds', default='')
    p.add_argument('--count', type=int, default=6)
    p.add_argument('--columns', type=int, default=10)
    p.add_argument('--size', type=int, default=96)
    p.add_argument('--apart', type=float, default=15, help='metres between two places')
    p.add_argument('--name', default='')
    p = sub.add_parser('missing', help='what the original shows and the film does not')
    p.add_argument('--film', type=Path, required=True)
    p.add_argument('--original', type=Path)
    p.add_argument('--least', type=int, default=12)
    p.add_argument('--kinds', default='', help='part of a class name, for the pictures')
    p.add_argument('--count', type=int, default=16)
    p = sub.add_parser('pairs', help='the largest patches of a measured film, before and after')
    p.add_argument('--film', type=Path, required=True)
    p.add_argument('--path', default='zoom')
    p.add_argument('--kinds', default='ground,rock,models,roads,grass,tree,small,people', help='parts of class names')
    p.add_argument('--count', type=int, default=25)
    args = parser.parse_args(argv)
    for name in ('output', 'film', 'original', 'payload', 'marker', 'data'):
        if isinstance(getattr(args, name, None), Path):
            setattr(args, name, getattr(args, name).resolve())
    if getattr(args, 'output', None) and (ROOT / 'work').resolve() not in args.output.parents:
        parser.error('The output holds game data; use a folder below work/.')
    return dict(payload=make_payload, film=film, measure=measure, missing=missing, pairs=pairs, strips=strips)[args.command](args)


if __name__ == '__main__':
    sys.exit(main())
