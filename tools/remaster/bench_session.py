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
from tools.graphics_lab.s7_play import command  # noqa: E402

BRIDGE_BUILD = 'lua-bridge-build-20261201-claude-05'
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


class Start(cadence.Game):
    """The cadence tool's launcher start with bench settings, or the same start with DXVK."""
    def __init__(self, root, case, size, config):
        for name, value in config.get('environment', {}).items():
            os.environ[name] = str(value)
        if config['renderer'] == 'on12':
            import on12_pipeline
            if config.get('manifest_sha256'):
                # A named development payload; every file in it is still checked against that manifest.
                on12_pipeline.QUALIFIED_PAYLOADS = on12_pipeline.QUALIFIED_PAYLOADS | {config['manifest_sha256']}
            super().__init__(root, Path(config['payload']).resolve(), case, size, config['upscale'], config['frame_limit'])
            self.session.settings['frame_generation'] = config['frame_generation']
        else:
            import display_settings
            threading.Thread.__init__(self, daemon=True)
            self.case, self.root, self.code, self.error, self.pid, self.session = case, root, None, None, None, None
            displays = display_settings.enumerate_displays()
            device = next(d for d in displays if d['primary'])['device']
            display_settings.prepare_windowed(root)
            self.arguments = ('-vSynch',) + tuple(display_settings.game_arguments(
                dict(device=device, width=size[0], height=size[1], mode='windowed'), displays))

    def run(self):
        if self.session:
            return super().run()
        import graphics_profile
        import launch_local
        spawn = launch_local.spawn_game
        # The launcher's fixed DXVK setting; without it DXVK draws black water (docs/GRAPHICS-START.md).
        dxvk = dict(DXVK_CONFIG=graphics_profile.SHADER_COMPATIBILITY + '; d3d9.samplerAnisotropy = -1')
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
    launch_local.verify_bundle(root)
    _, executable, _ = platform_standalone.load(root)
    if subprocess.run([str(root / platform_standalone.POLICY_FILE), 'check', str(executable)], capture_output=True, timeout=15).returncode:
        raise ValueError('The copy has no network filter; the bench never asks for elevation.')
    if digest(root / 'Base/Bin/d3d9.dll') != DXVK_SHA256:
        raise ValueError('The copy does not hold the DXVK d3d9.dll.')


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
        self.save = None

    def __enter__(self):
        verify_copy(self.root)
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
            wait_until(lambda: self.bridge.inject(self.work / BRIDGE_BUILD), 90, 'bridge injection', poll=1, abort=self.ended)
            wait_until(lambda: (self.bridge.live() or {}).get('state_present'), 90, 'UI Lua state', abort=self.ended)
            on12_background_pacing.set_background_pacing(self.case, True)
            self._wait(lambda: self.call('return state.currentMode == 1 and focalizer.created == true'), 90, 'main menu')
            self.report['start_seconds'] = round(time.monotonic() - started, 1)
        except BaseException as error:
            self.__exit__(type(error), error, None)
            raise
        return self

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
        self.start.join(60)
        self.report.update(exit_code=self.start.code, launch_error=self.start.error, still_running=self.start.is_alive(),
                           on12_reason=self.start.session.reason if self.start.session else None,
                           dxvk_restored=digest(self.root / 'Base/Bin/d3d9.dll') == DXVK_SHA256)
        if not self.start.is_alive():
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

    def verify(self):
        """Hard precondition of every capture: an open world that really reaches the screen."""
        if not cadence.world_open(self.bridge):
            raise RuntimeError('The world is not open; no capture.')
        if self.host:
            # Turns and presents go on when the scene host has failed and shows an old picture.
            before = self.live()
            wait_until(lambda: live(self.host)['presents'] > before['presents'], 10, 'live report', poll=0.05, abort=self.ended)
            after = self.live()
            if after['failure'] or after['reconstruction_applied'] <= before['reconstruction_applied']:
                raise RuntimeError(f"FSR does not run (host failure {after['failure']}, reject reason {after['temporal_reject_reason']}); no capture.")

    def resume(self):
        self.call('camera.bench.stop = nil Game.ResumeGame() return true')

    def wait_warm(self):
        if self.host:
            wait_until(lambda: warm(self.host), 150, 'warm scene', abort=self.ended)

    def apply_commands(self):
        """Host switch files: value commands with their own sequence counters."""
        for entry in self.config.get('commands', []):
            sequence = command(self.host, entry['file'], entry['sequence_key'], entry['value'])
            wait_until(lambda: live(self.host).get(entry['sequence_key']) == sequence, 20, entry['file'], poll=0.1, abort=self.ended)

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
        """Stand still at pose, always with the same FSR jitter phase.

        The host freezes the jitter while the camera stands, so the still image depends on the
        phase at which it stopped: a shift of a few hundredths of a pixel over the whole image.
        Every camera step advances the phase by one; approach the pose with as many steps as needed."""
        self.still(pose)
        phases = self.live().get('projection_jitter_phases') if self.host else 0
        if not phases:
            return
        for _ in range(3):
            phase = self._held_phase(phases)
            if phase == 0:
                return
            shift = 0.5 * math.dist(pose[:3], pose[3:])  # below one pixel a step counts as standing still
            near = [value + (shift if n % 3 == 0 else 0) for n, value in enumerate(pose)]
            steps = phases - phase
            self.path(near, pose, steps if steps > 1 else steps + phases)  # one step alone would not move
        raise RuntimeError('The jitter phase does not follow the camera steps.')

    def _held_phase(self, phases):
        """Phase once two later reports agree: the view stands and the report shows it."""
        last = []

        def held():
            value = self.live()
            if not last or value['presents'] != last[-1][0]:
                last.append((value['presents'], value['jitter_sequence']))
            return len(last) > 2 and last[-1][1] == last[-2][1]
        wait_until(held, 15, 'standing view', poll=0.05, abort=self.ended)
        return last[-1][1] % phases

    def path(self, start, end, frames, repeat=False):
        """Move linearly by one fixed step per game frame; repeat runs back and forth."""
        self.call(f"local b = camera.bench b.from, b.to, b.count = {lua(start)}, {lua(end)}, {int(frames)} "
                  f"b.first = b.frame b.mode = '{'repeat' if repeat else 'once'}' return true")

    def position(self):
        """Camera as the engine reports it: position and look-at point."""
        value = self.query('local a, b, c = GUI.GetCamTranslation() local d, e, f = GUI.GetCamLookAt() return {a, b, c, d, e, f}')
        return [value[str(n)] for n in range(1, 7)] if isinstance(value, dict) else value
