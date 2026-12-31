"""Run a four-bot Kingfredo match in the network-denied Gold bot lab.

Requires a Gold test copy under work/, a Kingfredo build of that copy and a
Gold bot adapter built with `native/build_gold.ps1 -GoldBotLab` into a private
work/ directory that holds `gold-bot-container.private.h` (written by
lab_container.py create). The game starts directly in that AppContainer, so
lab_container.py grant must cover the game copy, the adapter directory and the
case's parent directory. The game archives, profiles and guarded binaries are
restored and verified after the game closes. Outputs stay in the case directory.
"""
import argparse
import ctypes
from ctypes import wintypes
from datetime import datetime
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
from unittest import mock

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path[:0] = [str(ROOT), str(HERE)]
from tools.graphics_lab import game
from tools.shadow_detail.profile_guard import ProfileGuard
from play_kingfredo import files, read_checked, require_closed, restore, wait_closed
from bot_match import DEFAULT_ROSTER, GEOLOGY_STRATEGIES, MAP, SPEEDS, prepare, town_sectors
from sample_entry import cpu_ticks, sample
from match_clock import MatchClock, POPULATION_GETTERS
from execution_probe import job_flags
from lab_container import read_pin
from lab_channel import Channel
import hidden_lab

NO_PROGRESS_SECONDS = 105
END_GRACE_SECONDS = 10
POPULATION_EVERY_TURNS = 1000
CHANNEL_SECONDS = 3


def load_copy(source):
    """platform.load for an offline skirmish: only the network helper may be absent.

    The match runs in an AppContainer without network rights and never starts the
    helper, which only sets the rules for LAN and WePlay rooms. Every other file is
    checked as usual, and a helper that is present still has to match its pin.
    """
    platform = game.platform
    helper = platform.content.plain(source / platform.POLICY_FILE)
    if os.path.lexists(helper):
        return platform.load(source)
    digest = platform.content.digest
    recorded = json.loads((source / platform.RECORD).read_text(encoding='utf-8'))['files'][platform.POLICY_FILE]
    with mock.patch.object(platform.content, 'digest',
                           lambda path: recorded if Path(path) == helper else digest(path)):
        loaded = platform.load(source)
    print(json.dumps(dict(event='network-helper-absent', use='offline skirmish only')), flush=True)
    return loaded


def close_hung_window(owned, window):
    user = ctypes.WinDLL('user32', use_last_error=True)
    user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user.IsHungAppWindow.argtypes = [wintypes.HWND]
    user.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]

    def owned_and_hung():
        pid = wintypes.DWORD()
        return (user.GetWindowThreadProcessId(window, ctypes.byref(pid))
                and pid.value == owned.pid and user.IsHungAppWindow(window))

    owned.owned()
    if not owned_and_hung():
        return 'window-responsive-or-unmatched'
    user.PostMessageW(window, 0x0010, 0, 0)  # WM_CLOSE
    try:
        owned.wait(timeout=5, close=False)
        return 'closed'
    except subprocess.TimeoutExpired:
        if owned_and_hung():
            owned.terminate()
            return 'terminated-hung'
        return 'window-responsive-or-unmatched'


def run(source, adapter_directory, build, case, *, user_stop=False, speed=5, native_renderer=False,
        telemetry=True, policies=True, roster=DEFAULT_ROSTER, max_minutes=None, map_name=MAP,
        stalemate_turns=None, town_focus=None, teams=None, global_script=None, max_turns=None,
        buyers=None):
    roster = tuple(roster)
    source = hidden_lab.game_copy(source)
    case = game.lab_path(case)
    adapter_directory = game.lab_path(adapter_directory)
    if source == case or case.is_relative_to(source) or source.is_relative_to(case):
        raise ValueError('Choose separate game and case directories under work/.')
    container = read_pin(adapter_directory)
    case.mkdir()
    adapter = game.recovery.plain(adapter_directory / 'weplay_gold_bot_startup.dll')
    adapter_pin = game.digest(adapter)
    edition, executable, original_adapter = load_copy(source)
    executable_pin = game.digest(executable)
    profile = game.isolated_process.PROFILES[executable_pin]
    if edition['edition'] != 'gold' or profile[0] != 3:
        raise ValueError('The bot lab requires the verified Gold executable.')
    package = case / 'bundle'
    # Stream names of the in-memory output channel (match_sink.lua, lab_channel.py).
    report = 'scores'
    telemetry_name = 'telemetry' if telemetry else None
    receipt = prepare(game.recovery.plain(build), package, report, keep_open=user_stop, speed=speed,
                      telemetry=telemetry_name, policies=policies, roster=roster, map_name=map_name, teams=teams,
                      global_script=global_script, buyers=buyers,
                      town_focus=(town_sectors((source / 'Data/Base/BBA/Maps.bba').read_bytes(), map_name), town_focus)
                      if town_focus else None)
    variant = receipt.get('strategy')
    targets = files(source / 'Data/Base/BBA')
    # Files are moved into the copy, so the backups have to lie on the copy's drive.
    swap = case if case.drive.casefold() == source.drive.casefold() else source / 'LocalData' / f'bot-lab-{case.name}'
    backup = swap / 'archive-before'
    backup.mkdir(parents=True)
    backups = files(backup)
    monitor = owned = None
    progress = None
    stopped = False
    guard = ProfileGuard({
        **game.shared_profile_roots(),
        'portable': source / 'LocalData/ProfileRoot',
    }, case / 'profile-before')
    own_profile = source / 'LocalData/GoldBotProfileRoot'
    own_profile_backup = ProfileGuard({'isolated': own_profile}, case / 'isolated-before')
    captured_score = case / 'scores.private.csv'
    debug_log = case / 'debug.private.log'
    outputs = {report: captured_score, 'debug': debug_log}
    if telemetry:
        outputs[telemetry_name] = case / 'telemetry.private.csv'
    channel = Channel(outputs)
    immutable = {str(p): game.digest(p) for p in (executable, original_adapter, adapter)}
    renderer = executable.with_name('d3d9.dll')
    renderer_package = swap / 'renderer-backup'
    renderer_staged = False
    if native_renderer:
        immutable[str(renderer)] = game.graphics_profile.DXVK_SHA256
    result = {'strategy': variant}
    trace = case / 'lifecycle.private.jsonl'

    def record(event, **fields):
        entry = dict(event=event, at=datetime.now().astimezone().isoformat(), **fields)
        try:
            with trace.open('a', encoding='utf-8') as stream:
                stream.write(json.dumps(entry) + '\n')
        except OSError as error:
            print(json.dumps(dict(event='lifecycle-write-error', stage=event, error=type(error).__name__)),
                  flush=True)

    with game.graphics_profile.session_lock(source):
        require_closed(source)
        original = read_checked(targets, receipt['input_sha256'])
        altered = read_checked(files(package), receipt['output_sha256'])
        guard.capture()
        own_profile_backup.capture()
        for name, path in backups.items():
            game.graphics_profile.atomic_write(path, original[name], backup)
        game.memory_guard.observe_host_memory()
        try:
            try:
                job = job_flags()
            except OSError as error:
                job = {'query_error': error.winerror}
            record('supervisor-ready', pid=os.getpid(), parent=os.getppid(), **job)
            for name, path in targets.items():
                game.graphics_profile.atomic_write(path, altered[name], backup)
            read_checked(targets, receipt['output_sha256'])
            settings = game.platform.launch_environment(edition, executable, game.clean_environment(os.environ))
            settings['DXVK_LOG_PATH'] = str(case)
            if native_renderer:
                renderer_backup = renderer_package / 'Payload/Graphics/d3d9.dll'
                renderer_backup.parent.mkdir(parents=True)
                game.graphics_profile.atomic_write(renderer_backup, renderer.read_bytes(), renderer_backup.parent)
                game.graphics_profile.apply_launch_renderer(source, executable, renderer_package, 'native')
                renderer_staged = True
                settings = {key: value for key, value in settings.items() if not key.upper().startswith('DXVK_')}
                settings[game.graphics_profile.LAUNCH_RENDERER] = 'native'
            owned = game.isolated_process._launch(
                executable, adapter, executable_pin, profile, settings,
                ('-vSynch', '-noMapInMainMenu', '-width', '1280', '-height', '720'),
                gold_bot_lab_sha256=adapter_pin, gold_bot_lab_container=container)
            result.update(pid=owned.pid, native_initialized=owned.native_initialized,
                          kernel_isolation=owned.kernel_isolation, image_base=owned.image_base,
                          close_mode='user' if user_stop else 'automatic', requested_speed=speed,
                          renderer='native' if native_renderer else 'dxvk')
            (case / 'running.private.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
            record('game-started', **result)
            print(json.dumps(dict(event='verified-offline-gold-start', **result)), flush=True)
            monitor = game.memory_guard.DiagnosticSentinel(owned, case / 'memory.private.json', executable)
            monitor.start()
            last = time.monotonic()
            sampled = last
            previous_cpu = cpu_ticks(owned)
            clock = None
            previous_clock = None
            stop_request = case / 'stop-hung.private.json'
            stop_checked = False
            clock_sampled = 0
            channel_read = 0
            capacity_available = False
            capacity_turn = -POPULATION_EVERY_TURNS
            try:
                clock = MatchClock(owned)
                if variant in GEOLOGY_STRATEGIES:
                    clock.verify(POPULATION_GETTERS)
                    capacity_available = True
            except (OSError, RuntimeError, ValueError) as error:
                print(json.dumps(dict(event='clock-observation-unavailable', type=type(error).__name__)),
                      flush=True)
            started = time.monotonic()
            ended_at = None
            standing, standing_turn = None, 0
            while owned.poll() is None:
                # The observer writes an end row when the game declares a winner; end the
                # game shortly after instead of waiting for the result screen to close.
                if ended_at and time.monotonic() - ended_at > END_GRACE_SECONDS:
                    record('match-ended')
                    result['ended_by_runner'] = True
                    break
                # A time limit ends long lab matches; cleanup terminates the game and restores the copy.
                if max_minutes and time.monotonic() - started > max_minutes * 60:
                    record('time-limit', minutes=max_minutes)
                    result['time_limit'] = True
                    break
                if user_stop and not stop_checked and stop_request.is_file():
                    stop_checked = True
                    try:
                        request = json.loads(stop_request.read_text(encoding='utf-8'))
                        if request['pid'] != owned.pid or not isinstance(request['window'], int):
                            raise ValueError('Stop request does not identify the owned game window.')
                        record('owned-hung-close', outcome=close_hung_window(owned, request['window']))
                    except (OSError, RuntimeError, ValueError, KeyError, TypeError) as error:
                        record('owned-hung-close-error', error=type(error).__name__)
                if clock and time.monotonic() - clock_sampled >= 2:
                    clock_sampled = time.monotonic()
                    try:
                        observed = clock.sample()
                    except OSError:
                        observed = None
                    if observed and observed != previous_clock:
                        if (previous_clock is None
                                or observed['turn_duration_ms'] != previous_clock['turn_duration_ms']):
                            print(json.dumps(dict(event='native-map-clock', **observed)), flush=True)
                        (case / 'clock.private.json').write_text(json.dumps(observed) + '\n', encoding='utf-8')
                        previous_clock = observed
                        turn = observed['turn']
                        if capacity_available and turn < 0xFFFFFFFF and turn >= capacity_turn + POPULATION_EVERY_TURNS:
                            for slot in range(1, len(roster) + 1):
                                try:
                                    capacity = clock.population(slot)
                                except OSError:
                                    capacity = None
                                if capacity:
                                    with (case / 'population.private.jsonl').open('a', encoding='utf-8') as stream:
                                        stream.write(json.dumps(dict(turn=turn, slot=slot, **capacity)) + '\n')
                                    capacity_turn = turn
                if time.monotonic() - channel_read >= CHANNEL_SECONDS:
                    channel_read = time.monotonic()
                    try:
                        written = channel.collect(owned.child.process)
                    except OSError:
                        written = []
                    if 'debug' in written:
                        print(json.dumps(dict(event='lua-debug', lines=debug_log.read_text(
                            encoding='utf-8').splitlines()[-5:])), flush=True)
                    if report in written:
                        rows = [row for row in captured_score.read_text(encoding='utf-8').splitlines()
                                if row.startswith(('start,', 'progress,', 'end,'))]
                        if rows and rows[-1] != progress:
                            progress = rows[-1]
                            last = time.monotonic()
                            print(json.dumps(dict(event='score-update', row=progress)), flush=True)
                            fields = progress.split(',')
                            if fields[0] == 'end' and not ended_at:
                                ended_at = time.monotonic()
                            elif fields[0] == 'progress' and len(fields) >= 8 and fields[1].isdigit():
                                turn_now, points = int(fields[1]), fields[4:8]
                                if max_turns and turn_now >= max_turns:
                                    # Fixed-length points scenario: stop at the same turn in every match.
                                    record('turn-limit', turn=turn_now)
                                    result['turn_limit'] = True
                                    break
                                if points != standing:
                                    standing, standing_turn = points, turn_now
                                elif stalemate_turns and turn_now - standing_turn > stalemate_turns:
                                    # No point changed for a long time: count the match as a draw.
                                    record('stalemate', turn=turn_now, since=standing_turn)
                                    result['stalemate'] = True
                                    break
                if (case / 'stop.request').exists():
                    # Operator stop: end the owned game; cleanup restores the copy as usual.
                    record('operator-stop')
                    owned.owned()
                    owned.terminate()
                    stopped = True
                    break
                if not user_stop and time.monotonic() - last >= NO_PROGRESS_SECONDS:
                    owned.owned()
                    owned.terminate()
                    stopped = True
                    break
                if not user_stop and (not progress or previous_clock and previous_clock['turn'] <= 1) and time.monotonic() - sampled >= 12:
                    sampled = time.monotonic()
                    try:
                        actual_cpu = cpu_ticks(owned)
                        # A match that stands at turn 1 is recorded but not waited for (see configureSpeed in observe_match.lua).
                        if actual_cpu > previous_cpu and not progress:
                            last = sampled
                        print(json.dumps(dict(event='entry-observation', cpu_100ns=actual_cpu, **sample(owned),
                                              **(clock.state() if clock and progress else {}))),
                              flush=True)
                        previous_cpu = actual_cpu
                    except (OSError, RuntimeError) as error:
                        print(json.dumps(dict(event='entry-observation-unavailable', type=type(error).__name__)),
                              flush=True)
                time.sleep(0.3)
            channel.flush(final=True)
            if (result.get('time_limit') or result.get('ended_by_runner') or result.get('stalemate')
                    or result.get('turn_limit')):
                owned.owned()
                owned.terminate()
            result.update(exit_code=owned.wait(timeout=15, close=False), no_progress_stop=stopped,
                          last_observation=progress, channel_blocks_missing=channel.missing)
            record('game-exited', exit_code=result['exit_code'], clock=previous_clock)
        except game.isolated_process.NativeStartupError as error:
            result.update(startup_stage=error.native_start_stage, exit_code=error.native_exit_code)
            record('startup-error', **result)
            raise
        except BaseException as error:
            record('supervisor-error', error=type(error).__name__)
            raise
        finally:
            record('cleanup-start')
            # Restoring the copy must run even when ending the game fails
            # (match 52 left the lab archives installed after a MemoryError).
            try:
                if owned and owned.poll() is None:
                    if user_stop:
                        owned.wait(close=False)
                    else:
                        owned.owned()
                        owned.terminate()
                        owned.wait(timeout=15, close=False)
                if monitor:
                    monitor.close()
                if owned:
                    owned.close()
            finally:
                try:
                    if renderer_staged:
                        wait_closed(source)
                        game.graphics_profile.recover_launch_renderer(source, executable, renderer_package)
                finally:
                    restore(targets, backups, receipt, backup, source)
            guard.verify_unchanged()
            if any(game.digest(Path(path)) != pin for path, pin in immutable.items()):
                raise RuntimeError('A guarded binary changed.')
            result['restored'] = True
            if swap != case:
                shutil.rmtree(swap, ignore_errors=True)
            (case / 'result.private.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
            record('cleanup-finished')
            print(json.dumps(result), flush=True)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('game_copy', type=Path, help='Gold test copy under work/ or in a permitted lab folder')
    parser.add_argument('adapter_directory', type=Path,
                        help='GoldBotLab build directory under work/ with weplay_gold_bot_startup.dll')
    parser.add_argument('built_archives', type=Path, help='Kingfredo build of that copy (build_kingfredo.py)')
    parser.add_argument('case_directory', type=Path, help='Fresh case directory under work/')
    parser.add_argument('--user-stop', action='store_true',
                        help='Keep the result screen open; the player closes the game')
    parser.add_argument('--speed', type=int, choices=SPEEDS, default=5)
    parser.add_argument('--no-telemetry', action='store_true', help='Record only the score rows')
    parser.add_argument('--no-lab-policies', action='store_true',
                        help='Leave out the lab-only Lua policies (mines, frontier defence), as in multiplayer')
    parser.add_argument('--native-renderer', action='store_true', help='Use Windows Direct3D 9 instead of DXVK')
    parser.add_argument('--max-minutes', type=float,
                        help='End the match after this many minutes (the game is terminated, the copy restored)')
    parser.add_argument('--map', default=MAP, help='Skirmish map with four player slots')
    parser.add_argument('--max-turns', type=int,
                        help='Stop at this turn (36000 = 60 game minutes at 100 ms per turn)')
    parser.add_argument('--stalemate-turns', type=int,
                        help='End the match when no victory point changed for this many turns')
    parser.add_argument('--town-focus', type=float,
                        help='Lab only: multiply the value of the town sectors for every AI by this factor')
    parser.add_argument('--roster', default=','.join(DEFAULT_ROSTER),
                        help='Four AI display names in slot order, separated by commas')
    parser.add_argument('--sector-buyers', type=json.loads,
                        help='JSON {player name: bribe|clerics|both}: these computer players also take neutral sectors without soldiers')
    parser.add_argument('--global-script', help='Lua module under tools/ai-modding run each turn in the global state')
    parser.add_argument('--hidden', action='store_true',
                        help='Run on a desktop that is never shown; the copy must lie in a permitted lab folder')
    parser.add_argument('--teams', help='Team number per slot, e.g. 1,1,2,2 (default: one team each)')
    args = parser.parse_args()
    if args.hidden:
        hidden_lab.require_no_firewall_question(args.game_copy)
        container, _ = read_pin(game.lab_path(args.adapter_directory))
        log = game.lab_path(args.case_directory.with_name(args.case_directory.name + '.hidden.private.log'))
        command = [Path(__file__).resolve(), *(item for item in sys.argv[1:] if item != '--hidden')]
        raise SystemExit(hidden_lab.run_hidden(log, command, container))
    run(args.game_copy, args.adapter_directory, args.built_archives, args.case_directory,
        user_stop=args.user_stop, speed=args.speed, native_renderer=args.native_renderer,
        telemetry=not args.no_telemetry, policies=not args.no_lab_policies,
        roster=[name.strip() for name in args.roster.split(',')], max_minutes=args.max_minutes,
        map_name=args.map, stalemate_turns=args.stalemate_turns, town_focus=args.town_focus,
        teams=[int(team) for team in args.teams.split(',')] if args.teams else None,
        global_script=args.global_script, max_turns=args.max_turns,
        buyers=args.sector_buyers)


if __name__ == '__main__':
    main()
