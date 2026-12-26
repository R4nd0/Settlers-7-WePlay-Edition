"""One game start for the evidence bench: launch, bridge, save, fixed turn, exact camera.

The start itself is the launcher's own path, reused from tools.graphics_lab.
Camera and pause go through the Lua bridge only; nothing writes game state.
See docs/REMASTER-BENCH.md ("Camera control").
"""
import argparse
import ctypes as c
import hashlib
import json
import math
import os
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

SOURCE = Path(__file__).resolve().parents[2]
for entry in (SOURCE, SOURCE / 'tools/installer', SOURCE / 'tools/offline-ui'):
    if str(entry) not in sys.path:
        sys.path.insert(0, str(entry))

from tools.graphics_lab import on12_background_pacing, s7_fg_cadence as cadence  # noqa: E402
from tools.graphics_lab.s7_lua_bridge import Bridge, LuaError  # noqa: E402
from tools.graphics_lab.s7_measure import live, wait_until, warm  # noqa: E402
from tools.graphics_lab.s7_play import command, publish  # noqa: E402

BRIDGE_BUILD = 'lua-bridge-build-20261201-claude-05'
GOLD_BRIDGE_BUILD = 'lua-bridge-build-20261225-claude-06'  # ticks on Gold's frame clock
DXVK_SHA256 = '265888c31ca78dffa290c39cb7e50bfb02762590e41927906e46fb32f01497fa'

# Installed once per loaded world. camera.update is the only place where the
# game hands its camera to the engine, once per frame. Replacing it by a
# function that writes the bench pose gives exact positions without easing.
# "camera" and "focalizer" are ordinary Lua tables of the UI state and end
# with it. Coordinates are map units, z is absolute.
CAMERA = r'''
if not camera.bench then
  local bench = {frame = 0, first = 0, count = 0, mode = 'still', original = camera.update}
  camera.bench = bench
  function bench.set(p) bench.pose = p; GUI.SetCamPos(p[1], p[2], p[3]); GUI.SetCamLookAt(p[4], p[5], p[6]) end
  function bench.at(t)
    local a, b, p = bench.from, bench.to, {}
    for i = 1, 6 do p[i] = a[i] + (b[i] - a[i]) * t end
    return p
  end
  function camera.update()
    bench.frame = bench.frame + 1
    if bench.stop and not bench.stopped and Game.GetCurrentTurn() >= bench.stop then
      bench.stopped = Game.GetCurrentTurn()
      Game.PauseGame()
    end
    if not bench.pose then return bench.original() end
    if bench.mode ~= 'still' then
      local n = bench.frame - bench.first
      if bench.mode == 'once' and n >= bench.count then n = bench.count; bench.mode = 'still' end
      local t = n / bench.count % 2
      if t > 1 then t = 2 - t end
      bench.pose = bench.at(t)
    end
    bench.set(bench.pose)
  end
end
'''

def lua(pose):
    return '{' + ','.join(f'{float(value):.3f}' for value in pose) + '}'


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def dxvk_card(root, folder):
    """The launcher's card for this copy as DXVK variables, and DXVK's log beside the results."""
    import graphics_choice
    selected = graphics_choice._read_choice(root)
    chosen = {'DXVK_FILTER_DEVICE_NAME': selected['choice']} if selected['choice'] else {}
    return {**graphics_choice.automatic_card(selected, chosen), 'DXVK_LOG_PATH': str(folder)}


def used_card(folder):
    """The cards DXVK found and the one it opened, from its own log."""
    log = Path(folder) / 'Settlers7R_d3d9.log'
    if not log.is_file():
        return None
    lines = [line.partition('info:')[2].strip() for line in log.read_text(encoding='utf-8', errors='replace').splitlines()]
    found = [line[len('Found device: '):].rpartition(' (')[0] for line in lines if line.startswith('Found device: ')]
    used = [after.rstrip(':') for line, after in zip(lines, lines[1:]) if line == 'Creating device:']
    return dict(found=found, used=used[-1] if used else None)


class Start(cadence.Game):
    """The cadence tool's launcher start with bench settings, or the same start with DXVK."""
    def __init__(self, root, case, size, config):
        os.environ.update({name: str(value) for name, value in config.get('environment', {}).items()})
        if config['renderer'] == 'on12':
            import on12_pipeline
            original = on12_pipeline.dxwrapper_ini  # the cadence tool replaces it for another fixed cap
            self.restore = lambda: setattr(on12_pipeline, 'dxwrapper_ini', original)
            # manifest_sha256 names a development payload; every file is still checked against that manifest.
            super().__init__(root, Path(config['payload']).resolve(), case, size, config['upscale'], config['frame_limit'],
                             config.get('manifest_sha256'), remaster_data=True)  # effects are switched on in the running game
            self.session.settings['frame_generation'] = config['frame_generation']
        else:
            import display_settings
            threading.Thread.__init__(self, daemon=True)
            self.limiter, self.restore = False, lambda: None
            self.edition, self.executable = cadence.layout(root)
            self.case, self.root, self.code, self.error, self.pid, self.session = case, root, None, None, None, None
            displays = display_settings.enumerate_displays()
            device = next(d for d in displays if d['primary'])['device']
            self.dxvk = dxvk_card(root, case)
            display_settings.prepare_windowed(root)
            self.arguments = ('-vSynch',) + tuple(display_settings.game_arguments(
                dict(device=device, width=size[0], height=size[1], mode='windowed'), displays))
            if self.edition == 'gold':  # Gold takes its window size only from Options.ini
                import on12_pipeline
                import platform_standalone
                on12_pipeline.gold_screen_size(platform_standalone.options_path(root), size)

    def run(self):
        if self.session:
            return super().run()
        if self.edition == 'gold':
            try:
                self.code = cadence.start_gold(self.root, self.arguments, None, self.started, self.dxvk)
            except Exception as error:
                self.error = f'{type(error).__name__}: {error}'
            return
        import graphics_profile
        import launch_local
        spawn = launch_local.spawn_game
        # The launcher's fixed DXVK setting; without it DXVK draws black water (docs/graphics/DX9-LOOKS.md).
        dxvk = dict(self.dxvk, DXVK_CONFIG=graphics_profile.SHADER_COMPATIBILITY + '; d3d9.samplerAnisotropy = -1')
        launch_local.spawn_game = lambda root, _, environment, **options: spawn(root, self.arguments, {**environment, **dxvk}, **options)
        try:
            self.code = launch_local.run(argparse.Namespace(
                bundle=str(self.root), dotnet=str(self.root / 'Runtime/dotnet/dotnet.exe'), server=str(self.root / 'Server/S7Patcher.dll'),
                launch_game=True, local_connect_probe=True, choose_graphics=False, game_startup=self.started))
        except Exception as error:
            self.error = f'{type(error).__name__}: {error}'
        finally:
            launch_local.spawn_game = spawn


def verify_copy(root):
    """Refuse a copy that would need elevation or that still carries another renderer."""
    import launch_local
    import platform_standalone
    edition, executable = cadence.layout(root)
    if edition != 'gold':  # Gold has no local-bundle.json; load() above checked every pinned file
        launch_local.verify_bundle(root)
    if subprocess.run([str(root / platform_standalone.POLICY_FILE), 'check', str(executable)], capture_output=True, timeout=15).returncode:
        raise ValueError('The copy has no network filter; the bench never asks for elevation.')
    if digest(executable.with_name('d3d9.dll')) != DXVK_SHA256:
        raise ValueError('The copy does not hold the DXVK d3d9.dll.')
    return edition, executable


def window_of(pid):
    """The game's visible top-level window."""
    user, found = c.WinDLL('user32'), []
    user.GetWindowThreadProcessId.argtypes = [c.c_void_p, c.POINTER(c.c_ulong)]

    @c.WINFUNCTYPE(c.c_int, c.c_void_p, c.c_void_p)
    def each(window, _):
        owner = c.c_ulong()
        user.GetWindowThreadProcessId(window, c.byref(owner))
        if owner.value == pid and user.IsWindowVisible(c.c_void_p(window)):
            rect = (c.c_long * 4)()
            user.GetClientRect(c.c_void_p(window), rect)
            found.append((rect[2] * rect[3], window))
        return 1
    user.EnumWindows(each, None)
    if not found:
        raise RuntimeError('Game window not found.')
    return max(found)[1]


class PatientBridge(Bridge):
    """Reads are sent again when a request got lost."""
    def query(self, code, timeout=4.0, tries=4):
        for left in range(tries, 0, -1):
            try:
                return super().query(code, timeout)
            except (PermissionError, TimeoutError):
                if left == 1:
                    raise
                time.sleep(0.1)


class Session:
    """with Session(...) as game: a running copy; the regular exit and all checks happen on leaving."""
    def __init__(self, root, work, case, config, size):
        self.root, self.work, self.case, self.config, self.size = root, work, case, config, tuple(size)
        self.report = dict(config=config['name'])
        self.save, self.generation = None, (config['frame_generation'], 60)

    def __enter__(self):
        self.edition, self.executable = verify_copy(self.root)
        self.report['edition'] = self.edition
        self.case.mkdir(parents=True)
        shutil.copytree(self.root / 'LocalData/ProfileRoot', self.case / 'profile-backup')
        self.profile = cadence.profile_state(self.root)
        started = time.monotonic()
        self.start = Start(self.root, self.case, self.size, self.config)
        self.host = self.start.session.directory if self.start.session else None
        self.ended = lambda: not self.start.is_alive()
        self.bridge = PatientBridge(self.case)
        self.start.start()
        try:
            wait_until(lambda: (self.case / 'owned.private.json').exists(), 90, 'game process', abort=self.ended)
            if self.edition == 'gold':
                # Gold sets the pointer the bridge hooks while it starts; an earlier hook is lost.
                wait_until(self.drawing, 90, 'first pictures', poll=1, abort=self.ended)
            wait_until(lambda: self.bridge.inject(self.work / (GOLD_BRIDGE_BUILD if self.edition == 'gold' else BRIDGE_BUILD)), 90, 'bridge injection', poll=1, abort=self.ended)
            wait_until(lambda: (self.bridge.live() or {}).get('state_present'), 90, 'UI Lua state', abort=self.ended)
            on12_background_pacing.set_background_pacing(self.case, True)
            # A Gold copy without a confirmed profile stops at its profile page, which has no map behind it.
            menu = 'return state.currentMode == 1' + ('' if self.edition == 'gold' else ' and focalizer.created == true')
            self._wait(lambda: self.call(menu), 90, 'main menu')
            self.report['start_seconds'] = round(time.monotonic() - started, 1)
        except BaseException as error:
            self.__exit__(type(error), error, None)
            raise
        return self

    def drawing(self):
        """The game has a window and its frame loop runs."""
        try:
            window_of(self.start.pid)
        except RuntimeError:
            return False
        if self.host:
            return live(self.host).get('presents', 0) > 120
        self.window_since = getattr(self, 'window_since', None) or time.monotonic()
        return time.monotonic() - self.window_since > 12

    def __exit__(self, kind, error, _):
        if error is not None:
            self.report['error'] = f'{kind.__name__}: {error}'
            if self.host and self.host.exists():
                shutil.copytree(self.host, self.case / 'host-at-error', dirs_exist_ok=True)
        if self.start.is_alive() and self.start.pid:
            try:
                self.bridge.quit()
            except Exception as failure:
                self.report['quit_error'] = f'{type(failure).__name__}: {failure}'
                try:  # without the bridge: close the window, so that the start still restores the copy
                    c.WinDLL('user32').PostMessageW(c.c_void_p(window_of(self.start.pid)), 0x10, None, None)
                except (OSError, RuntimeError):
                    pass
        self.start.join(60)
        self.start.restore()
        for name in self.config.get('environment', {}):
            os.environ.pop(name, None)
        self.report.update(exit_code=self.start.code, launch_error=self.start.error, still_running=self.start.is_alive(),
                           on12_reason=self.start.session.reason if self.start.session else None,
                           dxvk_restored=digest(self.executable.with_name('d3d9.dll')) == DXVK_SHA256)
        if self.start.session:  # Direct3D 9, also below On12, uses the card of the display the window opens on
            import display_settings
            self.report['card'] = dict(display=next(d['adapter'] for d in display_settings.enumerate_displays() if d['primary']))
        else:
            self.report['card'] = used_card(self.case)
        if not self.start.is_alive():
            if self.edition == 'gold':  # the window size of the bench is not the copy's own setting
                own = 'LocalData/ProfileRoot/Profiles/Options.ini'
                backup = self.case / 'profile-backup/Profiles/Options.ini'
                if backup.exists():
                    (self.root / own).write_bytes(backup.read_bytes())
                else:
                    (self.root / own).unlink(missing_ok=True)
            after = cadence.profile_state(self.root)
            self.report['profile_changes'] = sorted(k for k in {*self.profile, *after} if self.profile.get(k) != after.get(k))
        (self.case / 'session.json').write_text(json.dumps(self.report, indent=2))

    # -- Lua -------------------------------------------------------------
    def call(self, code, tries=4):
        """Run a chunk that may run twice: an answer file can be locked for a moment or a request
        can get lost, and then the chunk is sent again."""
        for left in range(tries, 0, -1):
            try:
                return self.bridge.call(code, 4)
            except (PermissionError, TimeoutError):
                if left == 1:
                    raise
                time.sleep(0.1)

    def query(self, code):
        return cadence.answer(self.bridge, code)

    # -- world -----------------------------------------------------------
    def load(self, slot, stop_turn):
        """Load a save, take over the camera and pause at one fixed simulation turn."""
        if self.save == slot:
            return
        if self.report.get('worlds'):
            # A later world can stay behind its loading picture although world_open() says yes.
            raise RuntimeError('One world per game start; another save needs another start.')
        self.save = None
        self.bridge.call(f'state.restartWithSaveGame({int(slot)}) return true', 30)

        def opened():
            # An answer can still come from the world before; only a new one has no bench table.
            return self.call('return camera.bench == nil') and cadence.world_open(self.bridge)
        self._wait(opened, 180, f'save {slot} open (no message box, play camera active)')
        first = self.call(f'{CAMERA} camera.bench.stop = {int(stop_turn)} return Game.GetCurrentTurn()')
        self.save = slot
        self.report.setdefault('worlds', []).append(dict(slot=slot, first_turn=first, stop_turn=stop_turn))

    def _wait(self, predicate, seconds, what):
        """wait_until that also bears the bridge's silence while the UI state is replaced."""
        def attempt():
            try:
                return predicate()
            except (TimeoutError, LuaError):
                return None
        return wait_until(attempt, seconds, what, poll=0.1, abort=self.ended)

    def wait_paused(self):
        turn = wait_until(lambda: self.bridge.eval('camera.bench.stopped'), 120, 'fixed turn', poll=0.2, abort=self.ended)
        self.report['worlds'][-1]['paused_turn'] = turn
        return turn

    def hide_interface(self):
        """Hide HUD, pause box and hover texts: they depend on where the user's mouse happens
        to be. Not desktop.page: it holds the game view, and without it the host rejects every frame."""
        self.call("for _, name in ipairs({'frame', 'overlayFrame', 'secondLayerFrame', 'cutsceneFrame', 'formHandlingFrame'}) do "
                  "ui.hide(desktop[name]) end if game.pause.frame then ui.hide(game.pause.frame) end return true")

    def verify(self, before=None):
        """Hard precondition of every scene: an open world that really reaches the screen.
        before: an earlier live report; turns and presents also go on when the host has failed."""
        if not cadence.world_open(self.bridge):
            raise RuntimeError('The world is not open; no capture.')
        if self.host and before:
            after = self.live()
            if after['failure'] or after['reconstruction_applied'] <= before['reconstruction_applied']:
                raise RuntimeError(f"FSR does not run (host failure {after['failure']}, reject reason {after['temporal_reject_reason']}); no capture.")

    def resume(self):
        self.call('camera.bench.stop = nil Game.ResumeGame() return true')

    def wait_warm(self):
        if self.host:
            wait_until(lambda: warm(self.host), 150, 'warm scene', abort=self.ended)

    def apply(self, config, switches):
        """Switch to a configuration at run time and wait until the host reports it."""
        if not self.host:
            return
        sequences = {}
        for file, (key, value) in switches.items():
            if not value and key not in self.live():
                continue  # an older host without the effect is the same as the effect off
            sequences[key] = command(self.host, file, key, value)
        generation = config['frame_generation'], config['frame_limit'] if self.start.limiter else None
        if generation != self.generation:
            import on12_pipeline
            sequences['fg_sequence'] = self.live()['fg_sequence'] + 1
            raw = bytearray(on12_pipeline.frame_generation_command(sequences['fg_sequence'], generation[0], self.start.limiter))
            if self.start.limiter:
                raw[40:44] = config['frame_limit'].to_bytes(4, 'little')
            publish(self.host, 'on12-frame-generation.private.command', bytes(raw))
            self.generation = generation
        before = self.live()
        wait_until(lambda: self.confirmed(sequences, before), 20, 'switched configuration', poll=0.03, abort=self.ended)

    def confirmed(self, sequences, before):
        now = self.live()
        return all(now.get(key) == value for key, value in sequences.items()) and (
            'fg_sequence' not in sequences or self.generation[0] != 'on' or now['fg_presents'] > before['fg_presents'])

    def live(self):
        for _ in range(20):
            try:
                return live(self.host) if self.host else {}
            except (OSError, ValueError):
                time.sleep(0.02)
        raise RuntimeError('No live report.')

    # -- camera ----------------------------------------------------------
    def still(self, pose):
        self.call(f"camera.bench.mode = 'still' camera.bench.set({lua(pose)}) return true")

    def settle(self, pose):
        """Stand still at pose, always with the same FSR jitter phase, and let the image converge.

        With on12-rest-hold 0 or 1 the host freezes the jitter while the camera stands, so the still image depends on the
        phase at which it stopped: a shift of a few hundredths of a pixel over the whole image.
        Every camera step advances the phase by one; approach the pose with as many steps as needed."""
        for _ in range(4):
            state = self.after(lambda: self.still(pose))
            phases = state.get('projection_jitter_phases')
            if not phases:
                time.sleep(1)
                return
            if state.get('rest_cycles'):
                # The jitter runs on and the image is the mean over whole cycles: no phase to choose.
                self.after(lambda: None, 4 * phases)
                return
            steps = phases - state['jitter_sequence'] % phases
            if steps < 2:
                steps += phases  # one step alone would not move
            shift = 0.5 * math.dist(pose[:3], pose[3:])  # below one pixel a step counts as standing still
            near = [value + (shift if n % 3 == 0 else 0) for n, value in enumerate(pose)]
            state = self.after(lambda: self.path(near, pose, steps), steps + 30)
            if state['jitter_sequence'] % phases == 0:
                return
        raise RuntimeError('The jitter phase does not follow the camera steps.')

    def after(self, action, frames=4):
        """Live report written at least this many frames after the action."""
        action()
        if not self.host:
            return {}
        # The report is up to one interval old: the present counter now is at most 20 ahead of it.
        begun = self.live()['presents'] + 20
        return wait_until(lambda: (lambda state: state if state['presents'] >= begun + frames else None)(self.live()),
                          20, 'live report', poll=0.03, abort=self.ended)

    def path(self, start, end, frames, repeat=False):
        """Move linearly by one fixed step per game frame; repeat runs back and forth."""
        self.call(f"local b = camera.bench b.from, b.to, b.count = {lua(start)}, {lua(end)}, {int(frames)} "
                  f"b.first = b.frame b.mode = '{'repeat' if repeat else 'once'}' return true")

    def position(self):
        """Camera as the engine reports it: position and look-at point."""
        value = self.query('local a, b, c = GUI.GetCamTranslation() local d, e, f = GUI.GetCamLookAt() return {a, b, c, d, e, f}')
        return [value[str(n)] for n in range(1, 7)] if isinstance(value, dict) else value
