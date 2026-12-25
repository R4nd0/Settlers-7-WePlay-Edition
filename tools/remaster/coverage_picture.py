r"""The picture of what is still the game's own (docs/REMASTER-COVERAGE.md).

    python tools/remaster/coverage_picture.py --holder <name> --payload <On12 payload> --output work/coverage/<fresh>
        [--world 69:town,unitsnear,water,forest,tfar] [--world Maps/Skirmish/s00_m03_Glacier_Vale:start,near,far]

One command: builds the marker table and a private host from the current sources, puts
the host into a copy of the payload and starts the test copy once per --world, each under
its own machine lease. Result: sheet.png (left the game's own look, right the marker; grey
has a replacement, every colour is original) and draws.json (draws per frame and class).
The pictures are game pictures and the host is a lab build: never commit or ship them.
"""
import argparse
import collections
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/remaster')]
import coverage  # noqa: E402
import lease  # noqa: E402

HOST, MANIFEST = 'WePlayOn12SpatialLab.dll', 'on12-payload.json'
SIZE = 1920, 1080
WORLDS = '69:town,unitsnear,water,forest,tfar', 'Maps/Skirmish/s00_m03_Glacier_Vale:start,near,shore,far', 'Maps/Skirmish/s00_m06_Blazing_Heat:start,near,nriver,far'
SAVED = dict(town=(66000, 85500, 7200, 66000, 90500, 4000), units=(129355, 83559, 5100, 127900, 82500, 4000), unitsnear=(128655, 82900, 4550, 127900, 82500, 4000),
             water=(45773, 81268, 7000, 44000, 87000, 3500), forest=(74182, 58179, 6865, 73000, 62000, 4465), tfar=(60000, 40000, 36000, 60000, 85000, 4000))
# A fresh map: offset from the start position, height and distance of the camera.
FRESH = dict(start=(0, 0, 3500, 4500), near=(0, 0, 1500, 2100), far=(0, 0, 9000, 9000), north=(0, 12000, 3500, 4500), west=(-12000, 0, 3500, 4500),
             shore=(-11000, 2000, 2300, 3000), nriver=(2600, 20000, 5000, 6000), sriver=(-2000, -17500, 5000, 6000))
PROFILE = 'THE SETTLERS 7 - History Edition/Profiles.xml'


def once(text, old, new):
    if text.count(old) != 1:
        raise ValueError(f'Host source changed, expected once: {old[:60]}')
    return text.replace(old, new)


def host(folder, edit=None):
    """The current host with the marker as one more feature; also around the draws from memory. edit(folder): more lab changes."""
    shutil.copytree(ROOT / 'native', folder / 'native')
    shutil.copyfile(Path(__file__).with_name('coverage_marker.h'), folder / 'native/on12_spatial_hook_marker.h')
    path = folder / 'native/on12_spatial_hook_features.h'
    text = once(path.read_text('utf-8'), '#include "on12_spatial_hook_materials.h"', '#include "on12_spatial_hook_marker.h"\n#include "on12_spatial_hook_materials.h"')
    path.write_text(once(text, 'HookFeatures<', 'HookFeatures<MarkerFeature,'), 'utf-8')
    path = folder / 'native/on12_spatial_hook_device.h'
    text = path.read_text('utf-8')
    for slot in ('UINT,const void*,UINT)>(83)(d', 'const void*,D3DFORMAT,const void*,UINT)>(84)(d'):
        start = text.rindex('const HRESULT hr=', 0, text.index(slot))
        text = text[:start] + 'const Features::Draw features(d);' + text[start:]
    path.write_text(text, 'utf-8')
    if edit:
        edit(folder)
    # A long PATH breaks the compiler's own batch files.
    system, tools = os.environ['SystemRoot'], Path(os.environ['ProgramFiles(x86)']) / 'Microsoft Visual Studio/Installer'
    short = {**os.environ, 'PATH': f'{system}\\System32;{system};{system}\\System32\\WindowsPowerShell\\v1.0;{tools}'}
    log = subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', str(folder / 'native/on12_spatial_build.ps1'), '-OutputDirectory', str(folder / 'work/host')],
                         cwd=folder, env=short, capture_output=True, text=True, errors='replace')
    if log.returncode:
        raise RuntimeError('The marker host did not compile:\n' + (log.stdout + log.stderr)[-3000:])
    return folder / 'work/host' / HOST


def payload(source, library, target):
    """A copy of the payload with the marker host; returns the digest of its manifest."""
    import bench_session
    shutil.copytree(source, target)
    shutil.copyfile(library, target / HOST)
    manifest = json.loads((target / MANIFEST).read_text('utf-8'))
    manifest['files'][HOST] = bench_session.digest(library)
    (target / MANIFEST).write_text(json.dumps(manifest, indent=2), 'utf-8')
    return bench_session.digest(target / MANIFEST)


def open_map(game, name):
    import bench_session
    game.bridge.call(f'Network.SetGameMode(1) map.loadSetupMapConfig("{name}") assert(MapSetup.IsValid(), "setup") Network.StartGame() state.restartWithSetupMapConfig() return true', 30)
    ready = 'return state.currentMode == 4 and focalizer.created == true and focalizer.mode ~= 0 and Game.GetCurrentTurn() > 20'
    game._wait(lambda: game.call('return camera.bench == nil') and game.call(ready), 75, 'map open')
    first = game.call(f'{bench_session.CAMERA} camera.bench.stop = 0 return Game.GetCurrentTurn()')
    game.save = name
    game.report.setdefault('worlds', []).append(dict(slot=name, first_turn=first, stop_turn=0))


def pose(game, view, fresh):
    if not fresh:
        return SAVED[view]
    at = game.query('local a, b, c = GUI.GetCamLookAt() return {a, b, c}') if not hasattr(game, 'origin') else game.origin
    game.origin = at
    x, y, z = (at[str(n)] for n in (1, 2, 3))
    dx, dy, height, distance = FRESH[view]
    return x + dx, y + dy - distance, z + height, x + dx, y + dy, z


def play(args, table, folder, pin, world, case):
    """One game start; returns {view: draws per frame for each row of the table}."""
    import bench_capture
    import bench_session as bench
    from PIL import Image
    place, views = world.rsplit(':', 1)
    fresh, counts = '/' in place, {}
    config = dict(name=case.name, renderer='on12', payload=str(folder), manifest_sha256=pin, upscale='native', frame_limit=60, frame_generation='off')
    program = bench_capture.build(ROOT / 'work/bench-tools')
    with lease.hold(args.holder, sys.argv, args.wait):
        began = time.monotonic()
        try:
            with bench.Session(args.bundle, args.work, case, config, SIZE) as game:
                shutil.copyfile(table, game.host / 'on12-marker.private.bin')
                camera = bench_capture.Capture(program, bench.window_of(game.start.pid), SIZE)

                def switch(value):
                    wanted = bench.command(game.host, 'on12-marker.private.command', 'marker_sequence', value)
                    bench.wait_until(lambda: game.live()['marker_sequence'] == wanted, 20, 'marker', poll=0.03, abort=game.ended)

                def shot(name):
                    for value, label in ((0, 'plain'), (1, 'marker')):
                        switch(value)
                        time.sleep(0.9)
                        before = game.live()
                        if value:
                            time.sleep(0.8)
                        frames, _ = camera.record(1)
                        Image.fromarray(frames[0][..., 2::-1].copy()).save(case / f'{name}-{label}.png', compress_level=1)
                    after = game.live()
                    presents = max(1, after['marker_presents'] - before['marker_presents'])
                    old = before['marker_draws'] or [0] * len(after['marker_draws'])
                    counts[name] = dict(rows={n: round((b - a) / presents, 2) for n, (a, b) in enumerate(zip(old, after['marker_draws'])) if b > a},
                                        unknown=round((after['marker_unknown'] - before['marker_unknown']) / presents, 2), failure=after['failure'], failed=after['marker_failed'])
                    switch(0)
                shot('menu')
                if fresh:
                    open_map(game, place)
                else:
                    game.load(int(place), 56440 if place == '69' else 0)
                game.wait_paused()
                names = views.split(',')
                game.settle(pose(game, names[0], fresh))
                game.wait_warm()
                game.hide_interface()
                for name in names:
                    if time.monotonic() - began > lease.BUDGET - 16:
                        print(f'{place}: no time left for {name}', file=sys.stderr)
                        break
                    game.settle(pose(game, name, fresh))
                    shot(name)
        finally:
            # A fresh map marks itself as played; the profile of the test copy stays as it was.
            old, now = case / 'profile-backup' / PROFILE, args.bundle / 'LocalData/ProfileRoot' / PROFILE
            if fresh and old.is_file() and old.read_bytes() != now.read_bytes():
                shutil.copy2(old, now)
    (case / 'counts.json').write_text(json.dumps(counts))
    return counts


def classes(counts, rows):
    """{class: [draws of the game's own programs, draws with a replacement]} for one view."""
    result = collections.defaultdict(lambda: [0, 0])
    for n, draws in counts['rows'].items():
        result[rows[int(n)]['kind']][bool(rows[int(n)]['part'])] += draws
    return {label: [round(v) for v in pair] for label, pair in sorted(result.items(), key=lambda entry: -sum(entry[1]))}


def sheet(shots, target):
    from PIL import Image, ImageDraw
    page = Image.new('RGB', (1920, 540 * len(shots)))
    draw = ImageDraw.Draw(page)
    for n, (label, folder, name) in enumerate(shots):
        for column, kind in enumerate(('plain', 'marker')):
            page.paste(Image.open(folder / f'{name}-{kind}.png').convert('RGB').resize((960, 540)), (960 * column, 540 * n))
        draw.text((6, 540 * n + 6), f'{label} {name}', fill=(255, 255, 0))
    page.save(target)


def main(argv=None):
    work = lease.folder().parent
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--holder', required=True, help='agent name for the machine lease')
    parser.add_argument('--payload', type=Path, required=True, help='On12 payload of the same sources (its host is exchanged in a copy)')
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--world', action='append', help='<save slot or map>:<view>,...; one game start each')
    parser.add_argument('--wait', type=int, default=7200)
    parser.add_argument('--work', type=Path, default=work, help='private work folder of the main checkout')
    parser.add_argument('--bundle', type=Path, default=work / 'sg24', help='test copy with its network filter installed')
    args = parser.parse_args(argv)
    output = args.output.resolve()
    if (ROOT / 'work').resolve() not in output.parents:
        parser.error('The output holds game data; use a folder below work/.')
    worlds = args.world or list(WORLDS)
    for world in worlds:
        place, _, views = world.rpartition(':')
        if not place or not set(views.split(',')) <= set(FRESH if '/' in place else SAVED):
            parser.error(f'Unknown view in {world}')
    output.mkdir(parents=True)
    args.archive = args.bundle / 'Base/BBA'
    coverage.main(['marker', '--archive', str(args.archive), '--output', str(output / 'marker')])
    rows = json.loads((output / 'marker/marker.json').read_text())['rows']
    pin = payload(args.payload, host(output / 'source'), output / 'payload')
    shots, result = [], {}
    for n, world in enumerate(worlds):
        case = args.work / 'remaster' / args.holder / f'{output.name}-{n}-{os.getpid()}'
        for name, counts in play(args, output / 'marker/marker.bin', output / 'payload', pin, world, case).items():
            label = world.rsplit(':', 1)[0].rsplit('/', 1)[-1]
            if name == 'menu' and n:
                continue
            shots.append((label, case, name))
            result[f'{label} {name}'] = dict(classes=classes(counts, rows), unknown=counts['unknown'], failure=counts['failure'], failed=counts['failed'])
        sheet(shots, output / 'sheet.png')
        (output / 'draws.json').write_text(json.dumps(result, indent=1))
    print(json.dumps(result))
    return 0 if all(not v['failure'] and not v['failed'] for v in result.values()) else 1


if __name__ == '__main__':
    sys.exit(main())
