r"""Remaster evidence bench: does a change look different, is it stable, what does it cost?

    python tools/remaster/bench.py compare --holder F1 --a "" --b "upscale=performance" --output <name>

Runs configuration A, B and A again on five fixed scenes of the test copy,
each run under its own machine lease, and writes a comparison page
(index.html) and result.json below <work>/remaster/bench/<name>. Exit code 0:
nothing got worse beyond the noise of the two A runs; 1: something did; 2: a
run failed. --expect same also fails when any image changed (effect off).

A configuration is a comma separated list, or the path of a JSON file:
  renderer=on12|dxvk  payload=<folder>  manifest_sha256=<hash of a development payload>
  upscale=native|quality|performance  frame_generation=off|on|auto  frame_limit=60
  command:<host command file>:<sequence key in the live report>=<number>
  env:<NAME>=<value>

See docs/REMASTER-BENCH.md. Python 3.12+ with numpy, Pillow and pywin32.
"""
import argparse
import ctypes
import json
import re
import shutil
import subprocess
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
from bench_scenes import SCENES  # noqa: E402

DEFAULTS = dict(name='', renderer='on12', payload='G:/Claude/Projects/Weplay/rc4.18-pin/pkgtest/Payload/On12', upscale='quality',
                frame_generation='off', frame_limit=60)
CHOICES = dict(renderer=('on12', 'dxvk'), upscale=('native', 'quality', 'performance'), frame_generation=('off', 'on', 'auto'))
SIZE = (1920, 1080)
STILL_FRAMES, CHECKPOINTS, CANDIDATES, TIMING_SECONDS = 120, (.35, .7), 4, 3
TIMING_TRIES, OTHER_CORES, OTHER_GPU = 3, 2.0, 0.3  # other programs' busy cores and GPU share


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
    """Steady state figures; measured again when other work on the PC disturbed them."""
    for attempt in range(TIMING_TRIES):
        figures = timing_once(game, clock, record, name if attempt == 0 else f'{name}-{attempt + 1}')
        if not figures['disturbed']:
            break
    figures['attempts'] = attempt + 1
    return figures


def timing_once(game, clock, record, name):
    """One capture: PresentMon, GPU and CPU running time and host counters."""
    result = {}
    thread = threading.Thread(target=lambda: result.update(csv=record(game.work, game.case, name, TIMING_SECONDS)))
    before = game.live()
    thread.start()
    time.sleep(.5)
    first = clock.read()
    time.sleep(TIMING_SECONDS)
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


def reduce(folder, entry, raw):
    """Work left until the game has ended, so it disturbs no timing."""
    from PIL import Image
    np.save(folder / 'still.npy', raw['still'])
    for number, frames in enumerate(raw['path']):
        np.save(folder / f'path-{number}.npy', frames)
    for name in ('flicker', 'live'):
        if name in raw:
            images, times = raw[name]
            seconds = (times[-1] - times[0]) / 1e7
            figures, count = metrics.flicker(images, seconds)
            Image.fromarray(np.minimum(count * 32, 255).astype(np.uint8)).save(folder / f'{name}.png')
            if name == 'flicker':
                np.save(folder / 'average.npy', images.mean(0, dtype=np.float32))
            entry[name] = dict(figures, frames=len(times), seconds=seconds)


def run_scenes(args):
    """Subcommand run: one game start through all scenes (internal, below a lease)."""
    import bench_capture
    import bench_session
    from tools.graphics_lab import s7_fg_cadence as cadence
    config = json.loads(args.config.read_text(encoding='utf-8'))
    output, work = args.output, args.work
    program = bench_capture.build(work / 'remaster/bench-tools')
    result, raw = dict(config=config, scenes={}), {}
    factor = 1 if config['frame_generation'] == 'off' else 2
    begun = time.monotonic()

    def record(work, case, name, seconds):
        return cadence.record(work / cadence.PRESENTMON, case, name, seconds)
    with bench_session.Session(args.bundle, work, output / 'session', config, SIZE) as game:
        capture, clock = None, None
        for name in args.scenes:
            scene = SCENES[name]
            if game.save != scene['save']:
                game.load(scene['save'], scene['turn'])
                game.wait_paused()
                game.hide_interface()
                game.wait_warm()
                game.apply_commands()
            game.settle(scene['start'])
            if capture is None:
                capture = bench_capture.Capture(program, bench_session.window_of(game.start.pid), SIZE)
                processes = dict(game=game.start.pid)
                if game.host:
                    processes['worker'] = game.start.session.worker.pid
                clock = Clock(processes)
            time.sleep(1)  # the reconstruction converges on the new view
            game.verify()
            entry = result['scenes'][name] = dict(position=game.position())
            entry['still'] = timing(game, clock, record, f'{name}-still')
            images = raw[name] = dict(still=capture.record(1)[0][0].copy())
            images['flicker'] = capture.record(STILL_FRAMES * factor, luma=True)
            capture.begin((scene['frames'] + 45) * factor)
            game.path(scene['start'], scene['end'], scene['frames'])
            images['path'], entry['path'] = candidates(capture.end(scene['frames'] / 25 + 3)[0], scene['frames'])
            game.path(scene['start'], scene['end'], scene['frames'], repeat=True)
            time.sleep(.5)
            entry['move'] = timing(game, clock, record, f'{name}-move')
            game.still(scene['start'])
            if scene.get('live'):
                time.sleep(1)
                capture.begin(STILL_FRAMES * factor, luma=True)
                game.resume()
                images['live'] = capture.end(10)
            game.verify()
            print(f'{time.monotonic() - begun:.0f} s: {name}', flush=True)
        capture.close()
        result['worlds'] = game.report['worlds']
    for name in raw:
        (output / name).mkdir()
    with ThreadPoolExecutor() as pool:
        list(pool.map(lambda name: reduce(output / name, result['scenes'][name], raw[name]), raw))
    result.update(session=game.report, seconds=round(time.monotonic() - begun, 1))
    (output / 'run.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    return 0


# ------------------------------------------------------------- comparison ---

def leased_run(args, config, folder):
    """One run in its own process and lease; a failed On12 start is repeated once."""
    for attempt in (1, 2):
        target = folder if attempt == 1 else folder.with_name(folder.name + '-retry')
        target.mkdir(parents=True)
        (target / 'config.json').write_text(json.dumps(config, indent=2), encoding='utf-8')
        command = [sys.executable, '-B', str(HERE / 'lease.py'), 'run', '--holder', args.holder, '--wait', str(args.wait), '--',
                   sys.executable, '-B', str(HERE / 'bench.py'), 'run', '--config', str(target / 'config.json'), '--output', str(target),
                   '--work', str(args.work), '--bundle', str(args.bundle), '--scenes', *args.scenes]
        with (target / 'run.log').open('wb') as log:
            code = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT).returncode
        if code == 0:
            return target
        text = (target / 'run.log').read_text(errors='replace')
        if attempt == 1 and 'on12_start_failed' in text:
            print('On12 start failed once; the cause is in ' + str(target / 'run.log') + '. Repeating.', flush=True)
            continue
        raise RuntimeError(f'Run {folder.name} failed (exit {code}). Last lines of {target / "run.log"}:\n' + '\n'.join(text.splitlines()[-8:]))


def scene_measures(entry, still, average, path):
    """Flat measures of one scene in one run; image differences refer to run A."""
    host_still, host_move = entry['still']['host'], entry['move']['host']
    result = dict(flicker_pct=entry['flicker']['flicker_pct'], flicker_1hz_pct=entry['flicker']['flicker_1hz_pct'],
                  **{f'{state}_{unit}': sum(entry[state][unit].values()) for state in ('still', 'move') for unit in ('gpu_ms', 'cpu_ms')},
                  sharpness=metrics.sharpness(metrics.luma(still[1])),
                  average_diff=float(np.abs(average[0] - average[1]).mean()))
    if 'live' in entry:
        result['live_flicker_pct'] = entry['live']['flicker_pct']
    for state in ('still', 'move'):
        if 'present_mean_ms' in entry[state]:
            result[f'{state}_frame_ms'] = entry[state]['present_mean_ms']
    if 'present_p95_ms' in entry['move']:
        result['move_frame_p95_ms'] = entry['move']['present_p95_ms']
    if host_still and host_move:
        result.update(still_fsr_rejected=host_still['fsr_rejected'], move_fsr_rejected=host_move['fsr_rejected'])
    result.update({'still_' + key: value for key, value in metrics.compare(*still).items()})
    rows = [metrics.compare(*images) for images in path]
    result.update({'path_' + key: float(np.mean([row[key] for row in rows])) for key in rows[0]})
    return result


def report(output, runs, expect, seconds):
    """Pair the images, judge every measure and write page and JSON."""
    from PIL import Image
    begun = time.monotonic()
    data = {role: json.loads((folder / 'run.json').read_text(encoding='utf-8')) for role, folder in runs.items()}
    scenes, images = {}, output / 'images'
    images.mkdir(exist_ok=True)
    for name in data['a']['scenes']:
        still = {role: np.load(folder / name / 'still.npy') for role, folder in runs.items()}
        average = {role: np.load(folder / name / 'average.npy') for role, folder in runs.items()}
        paths = {role: [] for role in runs}
        for number in range(len(CHECKPOINTS)):
            candidates = {role: np.load(folder / name / f'path-{number}.npy') for role, folder in runs.items()}
            reference = candidates['a'][len(candidates['a']) // 2]
            grey = metrics.luma(reference[::4, ::4])
            for role, frames in candidates.items():
                chosen = metrics.pair(grey, [metrics.luma(frame[::4, ::4]) for frame in frames], len(frames) // 2)
                paths[role].append(frames[chosen])
        measures = {role: scene_measures(data[role]['scenes'][name], (still['a'], still[role]), (average['a'], average[role]), list(zip(paths['a'], paths[role]))) for role in runs}
        table = {key: metrics.judge(key, measures['a'][key], measures['repeat'][key], measures['b'][key], SCENES[name]['floors'].get(key))
                 for key in metrics.MEASURES if all(key in measures[role] for role in runs)}
        views = {}
        for view, pick in [('still', still)] + [(f'path{n + 1}', {role: paths[role][n] for role in runs}) for n in range(len(CHECKPOINTS))]:
            for role in ('a', 'b'):
                Image.fromarray(pick[role][..., 2::-1]).save(images / f'{name}-{view}-{role}.png', compress_level=3)
            Image.fromarray(metrics.difference_image(pick['a'], pick['b'])).save(images / f'{name}-{view}-diff.png', compress_level=3)
            Image.fromarray(metrics.difference_image(pick['a'], pick['repeat'])).save(images / f'{name}-{view}-noise.png', compress_level=3)
            views[view] = f'images/{name}-{view}'
        for role in ('a', 'b'):
            shutil.copyfile(runs[role] / name / 'flicker.png', images / f'{name}-flicker-{role}.png')
        scenes[name] = dict(title=SCENES[name]['title'], measures=table, views=views, flicker=f'images/{name}-flicker',
                            detail={role: {state: {key: data[role]['scenes'][name][state].get(key) for key in ('gpu_ms', 'cpu_ms', 'host', 'display_fps', 'display_sd_ms', 'other_cpu', 'other_gpu', 'disturbed',
                                                                                                           'longest_frame_ms')}
                                           for state in ('still', 'move')} for role in runs})
    busy = sum(value['seconds'] for value in data.values()) + time.monotonic() - begun
    result = dict(format='s7-remaster-bench-v1', a=data['a']['config'], b=data['b']['config'], size=list(SIZE),
                  seconds=round(busy), seconds_with_lease_waits=round(max(seconds, busy)),
                  run_seconds={role: value['seconds'] for role, value in data.items()},
                  gate=metrics.conclude({name: scene['measures'] for name, scene in scenes.items()}, expect), scenes=scenes,
                  worlds={role: value['worlds'] for role, value in data.items()})
    result['disturbed'] = [f'{role} {name} {state}' for name, scene in scenes.items() for role, states in scene['detail'].items()
                           for state, detail in states.items() if detail['disturbed']]
    (output / 'result.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    (output / 'index.html').write_text(bench_page.render(result), encoding='utf-8')
    return result


def compare(args):
    begun = time.monotonic()
    a, b = configuration(args.a), configuration(args.b)
    output = args.work / 'remaster/bench' / args.output
    output.mkdir(parents=True)
    runs = {}
    try:
        for role, config in (('a', a), ('b', b), ('repeat', a)):
            print(f'Run {role}: {config["name"]}', flush=True)
            runs[role] = leased_run(args, config, output / f'run-{role}')
    except RuntimeError as error:
        print(error, file=sys.stderr)
        return 2
    result = report(output, runs, args.expect, time.monotonic() - begun)
    for folder in runs.values():
        for path in folder.glob('*/*.npy'):
            path.unlink()
    gate = result['gate']
    print(json.dumps(dict(passed=gate['passed'], failed=gate['failed'], detected=len(gate['detected']), disturbed=result['disturbed'], seconds=result['seconds'], with_waits=result['seconds_with_lease_waits'],
                          page=str(output / 'index.html'))))
    return 0 if gate['passed'] else 1


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='action', required=True)
    work = lease.folder().parent
    for action in ('compare', 'run'):
        sub = commands.add_parser(action)
        sub.add_argument('--work', type=Path, default=work, help='private work folder of the main checkout')
        sub.add_argument('--bundle', type=Path, default=work / 'sg24', help='test copy with its network filter installed')
        sub.add_argument('--scenes', nargs='+', choices=list(SCENES), default=list(SCENES))
        if action == 'run':
            sub.add_argument('--config', type=Path, required=True)
            sub.add_argument('--output', type=Path, required=True)
        else:
            sub.add_argument('--a', default='', help='reference configuration')
            sub.add_argument('--b', required=True, help='changed configuration')
            sub.add_argument('--holder', required=True, help='agent name for the machine lease')
            sub.add_argument('--output', required=True, help='fresh folder name')
            sub.add_argument('--expect', choices=('change', 'same'), default='change')
            sub.add_argument('--wait', type=int, default=1800, help='seconds to wait for each lease')
    args = parser.parse_args(argv)
    return compare(args) if args.action == 'compare' else run_scenes(args)


if __name__ == '__main__':
    sys.exit(main())
