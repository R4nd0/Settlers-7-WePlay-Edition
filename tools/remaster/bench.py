r"""Remaster evidence bench: does a change look different, is it stable, what does it cost?

    python tools/remaster/bench.py --holder F1 --b "command:<file>:<key>=1" --output <name>

One game start: A and B are switched at run time in the same world and pose,
scene by scene, and judged against stored noise figures of identical runs.
The command holds the machine lease itself and frees it before it evaluates.
Result: <work>/remaster/bench/<name>/index.html and result.json. Exit code 0:
nothing got worse than the noise allows; 1: something did; 2: a run failed.
--expect same also fails when any image changed (effect off).

A configuration is a comma separated list, or the path of a JSON file:
  frame_generation=off|on|auto            switched at run time
  command:<file>:<sequence key>=<number>  switched at run time
  frame_limit=60                          at run time if the payload has its own limiter
  renderer=on12|dxvk  payload=<folder>  manifest_sha256=<hash of a development payload>
  upscale=native|quality|performance  env:<NAME>=<value>
A difference in one of the last two lines needs a second game start (own lease).

See docs/REMASTER-BENCH.md. Python 3.12+ with numpy, Pillow and pywin32.
"""
import argparse
import ctypes
import json
import re
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import bench_metrics as metrics  # noqa: E402
import bench_page  # noqa: E402
import lease  # noqa: E402
from bench_scenes import DEFAULT, SCENES  # noqa: E402

DEFAULTS = dict(name='', renderer='on12', payload='G:/Claude/Projects/Weplay/rc4.18-pin/pkgtest/Payload/On12', upscale='quality',
                frame_generation='off', frame_limit=60)
CHOICES = dict(renderer=('on12', 'dxvk'), upscale=('native', 'quality', 'performance'), frame_generation=('off', 'on', 'auto'))
SIZE = (1920, 1080)
STILL_FRAMES, CHECKPOINTS, CANDIDATES, TIMING_SECONDS = 120, (.35, .7), 4, 3
OTHER_CORES, OTHER_GPU = 2.0, 0.3  # above this share of other programs a timing is repeated once
NOISE = json.loads((HERE / 'bench_noise.json').read_text(encoding='utf-8'))
# Values the launcher ships; a side that does not name a switch of the other side gets these.
SHIPPED = {'on12-reactive-grade.private.command': 0x80000000 | 64 | 128 << 8, 'on12-camera-motion.private.command': 2519,
           'on12-static-blend.private.command': 1, 'on12-remaster.private.command': 0, 'on12-material.private.command': 0, 'on12-water.private.command': 0, 'on12-foliage.private.command': 0, 'on12-roads.private.command': 0, 'on12-farground.private.command': 0, 'on12-units.private.command': 0, 'on12-ui.private.command': 0,
           'on12-effects.private.command': 0,
           'on12-cloth.private.command': 0, 'on12-geometry.private.command': 0,
           'on12-rest-hold.private.command': 1}


# ---------------------------------------------------------- configuration ---

def configuration(text):
    """Parse one configuration; unknown keys and values are errors, not defaults."""
    text = text.strip()
    if text.endswith('.json'):
        given = json.loads(Path(text).read_text(encoding='utf-8'))
    else:
        given = {}
        for item in filter(None, (part.strip() for part in text.split(','))):
            key, separator, value = item.partition('=')
            if not separator:
                raise ValueError(f'Expected key=value: {item}')
            if key.startswith('command:'):
                _, file, sequence_key = key.split(':')
                given.setdefault('commands', []).append(dict(file=file, sequence_key=sequence_key, value=int(value, 0)))
            elif key.startswith('env:'):
                given.setdefault('environment', {})[key[4:]] = value
            else:
                given[key] = int(value) if key == 'frame_limit' else value
    unknown = set(given) - set(DEFAULTS) - {'manifest_sha256', 'commands', 'environment'}
    if unknown:
        raise ValueError(f'Unknown setting: {", ".join(sorted(unknown))}')
    result = {**DEFAULTS, **given}
    for key, allowed in CHOICES.items():
        if result[key] not in allowed:
            raise ValueError(f'{key} must be one of {", ".join(allowed)}')
    if result['renderer'] == 'dxvk' and set(given) - {'name', 'renderer', 'environment'}:
        raise ValueError('DXVK takes no On12 settings.')
    if not re.fullmatch('[0-9a-f]{64}', result.get('manifest_sha256', '0' * 64)):
        raise ValueError('manifest_sha256 must be 64 lower case hex digits.')
    result['name'] = result['name'] or text or 'default'
    return result


def switches(config, other):
    """{file: (sequence key, value)} for every switch that one of the two sides names."""
    given = {entry['file']: (entry['sequence_key'], entry['value']) for entry in config.get('commands', [])}
    for entry in other.get('commands', []):
        if entry['file'] not in given:
            if entry['file'] not in SHIPPED:
                raise ValueError(f'Name the value of {entry["file"]} on both sides; its shipped value is not known here.')
            given[entry['file']] = entry['sequence_key'], SHIPPED[entry['file']]
    return given


def one_start(a, b):
    """True if B can be reached from A at run time."""
    keys = ['renderer', 'payload', 'manifest_sha256', 'upscale', 'environment']
    manifest = Path(a['payload']) / 'on12-payload.json'
    if a['frame_limit'] != b['frame_limit'] and not (manifest.is_file() and json.loads(manifest.read_text(encoding='utf-8')).get('frame_limiter')):
        keys.append('frame_limit')
    return all(a.get(key) == b.get(key) for key in keys)


# --------------------------------------------------------------- one run ---

class Clock:
    """Running time per process: GPU (Windows "GPU Engine" counters, all engines) and CPU (all threads)."""
    def __init__(self, processes):
        import win32api
        import win32pdh
        import win32process
        self.times = win32process.GetProcessTimes
        self.handles = {role: win32api.OpenProcess(0x1000, False, pid) for role, pid in processes.items()}
        self.pdh, self.processes = win32pdh, processes
        self.query = win32pdh.OpenQuery()
        self.counter = win32pdh.AddEnglishCounter(self.query, r'\GPU Engine(*)\Running Time')

    def read(self):
        """(time, GPU by role, CPU by role); role "others" is the rest of the PC."""
        self.pdh.CollectQueryData(self.query)
        rows = self.pdh.GetFormattedCounterArray(self.counter, self.pdh.PDH_FMT_LARGE | self.pdh.PDH_FMT_NOSCALE)
        roles = {pid: role for role, pid in self.processes.items()}
        gpu = dict.fromkeys([*self.processes, 'others'], 0)
        for name, value in rows.items():
            gpu[roles.get(int(name.split('_')[1]), 'others')] += value
        cpu = {}
        for role, handle in self.handles.items():
            times = self.times(handle)
            cpu[role] = times['KernelTime'] + times['UserTime']
        idle, kernel, user = (ctypes.c_uint64() for _ in range(3))
        ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user))  # kernel includes idle
        cpu['others'] = kernel.value + user.value - idle.value - sum(cpu.values())
        return time.perf_counter(), gpu, cpu


def timing(game, clock, record, name):
    """Steady state figures; measured once more when other work on the PC disturbed them."""
    figures = timing_once(game, clock, record, name)
    if figures['disturbed']:
        figures = timing_once(game, clock, record, name + '-2')
    return figures


def timing_once(game, clock, record, name):
    """One capture: PresentMon, GPU and CPU running time and host counters."""
    result = {}
    thread = threading.Thread(target=lambda: result.update(csv=record(game.work, game.case, name, TIMING_SECONDS)))
    before = game.live()
    thread.start()
    time.sleep(.4)  # PresentMon starts
    first = clock.read()
    time.sleep(TIMING_SECONDS - .4)
    last = clock.read()
    thread.join()
    figures = metrics.frame_times(result['csv'])
    seconds = last[0] - first[0]
    frames = figures.pop('present_fps', figures['display_fps'] / 2)  # frame generation doubles the display rate
    for index, name in ((1, 'gpu_ms'), (2, 'cpu_ms')):
        busy = {role: (last[index][role] - first[index][role]) / 10_000 / seconds for role in first[index]}  # ms per second
        figures['other_' + name[:3]] = busy.pop('others') / 1000  # busy cores, busy engines
        figures[name] = {role: value / frames for role, value in busy.items()}
    figures['disturbed'] = figures['other_cpu'] > OTHER_CORES or figures['other_gpu'] > OTHER_GPU
    figures['host'] = metrics.host_figures(before, game.live())
    return figures


def candidates(images, scene_frames):
    """A few frames around each checkpoint of the path; the pose match picks one later."""
    first, last = metrics.motion_span([metrics.luma(image[::4, ::4]) for image in images])
    if last - first < scene_frames / 4:  # also proves that the image is the world and no loading picture
        raise RuntimeError('The captured image does not follow the camera path; no valid scene.')
    centres = [round(first + share * (last - first)) for share in CHECKPOINTS]
    return [images[max(0, centre - CANDIDATES):centre + CANDIDATES + 1].copy() for centre in centres], dict(first=first, last=last, frames=len(images))


def scene_run(game, capture, clock, record, name, role, full):
    """One configuration in one scene: figures and images, nothing is evaluated here."""
    scene, label = SCENES[name], f'{name}-{role}'
    factor = 2 if game.generation[0] == 'on' else 1  # generated frames are captured too
    before = game.live()
    game.settle(scene['start'])
    entry, images = {}, {}
    if full:
        entry['still'] = timing(game, clock, record, label + '-still')
    images['flicker'] = capture.record(STILL_FRAMES * factor, luma=True)
    images['still'] = capture.record(1)[0][0].copy()
    capture.begin((scene['frames'] + 15) * factor)
    game.path(scene['start'], scene['end'], scene['frames'])
    images['path'], entry['path'] = candidates(capture.end(scene['frames'] / 25 + 3)[0], scene['frames'])
    game.path(scene['start'], scene['end'], scene['frames'], repeat=True)
    entry['move'] = timing(game, clock, record, label + '-move')
    game.verify(before)
    return entry, images


def game_run(args, output, start, plan, phases):
    """One game start under one lease. plan: [(scene, [(role, config, switches), ...])]."""
    import bench_capture
    import bench_session
    from tools.graphics_lab import s7_fg_cadence as cadence
    program = bench_capture.build(args.work / 'remaster/bench-tools')
    monitor = cadence.pacing.telemetry.validate_presentmon(args.work / cadence.PRESENTMON)
    results = {}

    def lap(name):
        nonlocal begun
        now = time.monotonic()
        phases[name] = round(phases.get(name, 0) + now - begun, 1)
        begun = now
        print(f'{phases[name]:6.1f} s  {name}', flush=True)

    def record(work, case, name, seconds):
        return cadence.record(monitor, case, name, seconds)
    asked = time.monotonic()
    with lease.hold(args.holder, sys.argv, args.wait):
        locked = begun = time.monotonic()
        with bench_session.Session(args.bundle, args.work, output, start, SIZE) as game:
            lap('start')
            game.load(SCENES[plan[0][0]]['save'], SCENES[plan[0][0]]['turn'])
            game.wait_paused()
            game.wait_warm()
            game.hide_interface()
            lap('load')
            capture = bench_capture.Capture(program, bench_session.window_of(game.start.pid), SIZE)
            clock = Clock(dict(game=game.start.pid, **(dict(worker=game.start.session.worker.pid) if game.host else {})))
            for name, steps in plan:
                for role, config, wanted in steps:
                    game.apply(config, wanted)
                    results[role, name] = scene_run(game, capture, clock, record, name, role, args.full)
                    lap(f'scene {name}')
            if args.full and SCENES[plan[-1][0]].get('live'):
                game.settle(SCENES[plan[-1][0]]['start'])
                capture.begin(STILL_FRAMES, luma=True)
                game.resume()
                entry, images = results[plan[-1][1][-1][0], plan[-1][0]]
                images['live'] = capture.end(10)
            capture.close()
        lap('quit')
        phases['lease'] = round(phases.get('lease', 0) + time.monotonic() - locked, 1)
    phases['wait'] = round(phases.get('wait', 0) + locked - asked, 1)
    if game.report['exit_code'] != 0 or not game.report['dxvk_restored'] or game.report.get('profile_changes') != []:
        raise RuntimeError(f'The game did not end cleanly: {json.dumps(game.report)}')
    return results


# ------------------------------------------------------------- evaluation ---

def reduce(item):
    """Flicker figures and the 2 s average of one still view."""
    entry, images = item
    for name in ('flicker', 'live'):
        if name in images:
            frames, times = images.pop(name)
            seconds = (times[-1] - times[0]) / 1e7
            entry[name], count = metrics.flicker(frames, seconds)
            if name == 'flicker':
                images['map'], images['average'] = np.minimum(count * 32, 255).astype(np.uint8), frames.mean(0, dtype=np.float32)


def scene_measures(entry, still, average, path):
    """Flat measures of one scene in one configuration; image differences refer to A."""
    result = dict(flicker_pct=entry['flicker']['flicker_pct'], flicker_1hz_pct=entry['flicker']['flicker_1hz_pct'],
                  sharpness=metrics.sharpness(metrics.luma(still[1])), average_diff=float(np.abs(average[0] - average[1]).mean()))
    if 'live' in entry:
        result['live_flicker_pct'] = entry['live']['flicker_pct']
    for state in ('still', 'move'):
        figures = entry.get(state)
        if figures:
            result.update({f'{state}_{unit}': sum(figures[unit].values()) for unit in ('gpu_ms', 'cpu_ms')})
            if 'present_mean_ms' in figures:
                result[f'{state}_frame_ms'] = figures['present_mean_ms']
                if state == 'move':
                    result['move_frame_p95_ms'] = figures['present_p95_ms']
            if figures['host']:
                result[f'{state}_fsr_rejected'] = figures['host']['fsr_rejected']
    result.update({'still_' + key: value for key, value in metrics.compare(*still).items()})
    rows = [metrics.compare(*images) for images in path]
    result.update({'path_' + key: float(np.mean([row[key] for row in rows])) for key in rows[0]})
    return result


def evaluate(name, roles, folder):
    """Pair the moving images, judge every measure and write the images of one scene."""
    from PIL import Image
    entries = {role: entry for role, (entry, _) in roles.items()}
    images = {role: value for role, (_, value) in roles.items()}
    paths = {role: [] for role in roles}
    for number in range(len(CHECKPOINTS)):
        reference = images['a']['path'][number]
        grey = metrics.luma(reference[len(reference) // 2][::4, ::4])
        for role in roles:
            frames = images[role]['path'][number]
            paths[role].append(frames[metrics.pair(grey, [metrics.luma(frame[::4, ::4]) for frame in frames], len(frames) // 2)])
    a = images['a']
    measures = {role: scene_measures(entries[role], (a['still'], images[role]['still']), (a['average'], images[role]['average']),
                                     list(zip(paths['a'], paths[role]))) for role in roles}
    repeat, stored = measures.get('repeat'), NOISE['spread'].get(name, {})
    table = {key: metrics.judge(key, measures['a'][key], measures['b'][key], stored.get(key, 0), repeat[key] if repeat else None)
             for key in metrics.MEASURES if all(key in values for values in measures.values())}

    def save(image, label):
        Image.fromarray(image).save(folder / f'{name}-{label}.png', compress_level=1)
    views = {}
    for view, pick in [('still', {role: images[role]['still'] for role in roles})] + [
            (f'path{n + 1}', {role: paths[role][n] for role in roles}) for n in range(len(CHECKPOINTS))]:
        for role in ('a', 'b'):
            save(pick[role][..., 2::-1], f'{view}-{role}')
        save(metrics.difference_image(pick['a'], pick['b']), f'{view}-diff')
        if repeat:
            save(metrics.difference_image(pick['a'], pick['repeat']), f'{view}-noise')
        views[view] = f'images/{name}-{view}'
    for role in ('a', 'b'):
        save(images[role]['map'], f'flicker-{role}')
    return dict(title=SCENES[name]['title'], measures=table, views=views, flicker=f'images/{name}-flicker',
                detail={role: {state: entry[state] for state in ('still', 'move') if state in entry} for role, entry in entries.items()})


def report(output, a, b, results, expect, phases):
    """All evaluation, after the lease is free: page and JSON."""
    begun = time.monotonic()
    (output / 'images').mkdir()
    names = list(dict.fromkeys(name for _, name in results))
    with ThreadPoolExecutor() as pool:
        list(pool.map(reduce, results.values()))
        done = list(pool.map(lambda name: evaluate(name, {role: value for (role, scene), value in results.items() if scene == name},
                                                   output / 'images'), names))
    scenes = dict(zip(names, done))
    phases['evaluate'] = round(time.monotonic() - begun, 1)
    result = dict(format='s7-remaster-bench-v2', a=a, b=b, size=list(SIZE), phases=phases, noise=NOISE['source'],
                  gate=metrics.conclude({name: scene['measures'] for name, scene in scenes.items()}, expect), scenes=scenes,
                  disturbed=[f'{role} {name} {state}' for name, scene in scenes.items() for role, states in scene['detail'].items()
                             for state, detail in states.items() if detail['disturbed']])
    (output / 'result.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    (output / 'index.html').write_text(bench_page.render(result), encoding='utf-8')
    return result


def compare(args):
    a, b = configuration(args.a), configuration(args.b)
    sides = dict(a=(a, switches(a, b)), b=(b, switches(b, a)))
    together = one_start(a, b)
    output = args.work / 'remaster/bench' / args.output
    output.mkdir(parents=True)
    names, phases, results = [name for name in SCENES if name in args.scenes], {}, {}
    if together:
        # The side of the scene before goes first, so every scene needs one switch.
        orders = [('a', 'b') if n % 2 == 0 else ('b', 'a') for n in range(len(names))]
        starts = [[(name, [(role, *sides[role]) for role in order]) for name, order in zip(names, orders)]]
        if args.full:
            starts[0] = [(name, [(role, *sides[role]) for role in ('a', 'b')] + [('repeat', *sides['a'])]) for name in names]
    else:
        print('A and B differ in a start setting: two game starts.', flush=True)
        starts = [[(name, [(role, *sides[role[0] if role != 'repeat' else 'a'])]) for name in names]
                  for role in (('a', 'b', 'repeat') if args.full else ('a', 'b'))]
    begun = time.monotonic()
    try:
        for number, plan in enumerate(starts):
            start = dict(plan[0][1][0][1])
            if together and 'off' != b['frame_generation']:
                start['frame_generation'] = b['frame_generation']  # the worker's processor choice is made at the start
            for attempt in (1, 2):
                case = output / f'run-{number + 1}{"-retry" * (attempt - 1)}'
                try:
                    results.update(game_run(args, case, start, plan, phases))
                    break
                except (RuntimeError, TimeoutError) as error:
                    log = case / 'session.json'
                    if attempt == 2 or not log.exists() or 'on12_start_failed' not in log.read_text(encoding='utf-8'):
                        raise
                    print(f'{error}\nRepeating the start once.', flush=True)
    except (RuntimeError, TimeoutError, ValueError) as error:
        print(f'{type(error).__name__}: {error}', file=sys.stderr)
        return 2
    result = report(output, a, b, results, args.expect, phases)
    phases['total'] = round(time.monotonic() - begun - phases['wait'], 1)
    (output / 'result.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    gate = result['gate']
    print(json.dumps(dict(passed=gate['passed'], failed=gate['failed'], detected=len(gate['detected']), repeat_advised=gate['close'],
                          disturbed=result['disturbed'], phases=phases, page=str(output / 'index.html'))))
    return 0 if gate['passed'] else 1


def main(argv=None):
    work = lease.folder().parent
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--holder', required=True, help='agent name for the machine lease')
    parser.add_argument('--a', default='', help='reference configuration (default: as shipped)')
    parser.add_argument('--b', required=True, help='changed configuration')
    parser.add_argument('--output', required=True, help='fresh folder name')
    parser.add_argument('--scenes', nargs='+', choices=list(SCENES), default=list(DEFAULT), help='the scenes the change can affect')
    parser.add_argument('--full', action='store_true', help='once per wave: all scenes, timing of the still view, A repeated')
    parser.add_argument('--expect', choices=('change', 'same'), default='change')
    parser.add_argument('--wait', type=int, default=7200, help='seconds to wait for the lease')
    parser.add_argument('--work', type=Path, default=work, help='private work folder of the main checkout')
    parser.add_argument('--bundle', type=Path, default=work / 'sg24', help='test copy with its network filter installed')
    args = parser.parse_args(argv)
    if args.full:
        args.scenes = list(SCENES)
    return compare(args)


if __name__ == '__main__':
    sys.exit(main())
