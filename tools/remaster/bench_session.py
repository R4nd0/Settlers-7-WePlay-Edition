"""One game start for the evidence bench: launch, bridge, save, fixed turn, exact camera.

The start itself is the launcher's own path, reused from tools.graphics_lab.
Camera and pause go through the Lua bridge only; nothing writes game state.
See docs/REMASTER-BENCH.md ("Camera control").
"""
import argparse
import ctypes as c
import hashlib
import json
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
if not weplayBench then
  local bench = {frame = 0, first = 0, count = 0, mode = 'still', original = camera.update}
  weplayBench = bench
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

# Game.InMapMode() and a warm host are already true behind a loading screen that
# never closes. Only these show that the player's world really is open.
WORLD_OPEN = ('Game.InMapMode() and game and game.started == true and camera and camera.isCreated() == true '
              'and focalizer and focalizer.created == true and focalizer.mode ~= 0')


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
        """As the cadence tool, for both renderers. With the local login the copy opens saved
        games like a player's start does; without it a message box stops them (see world_open)."""
        import launch_local
        spawn = launch_local.spawn_game
        launch_local.spawn_game = lambda root, _, environment, **options: spawn(root, self.arguments, environment, **options)
        try:
            self.code = launch_local.run(argparse.Namespace(
                bundle=str(self.root), dotnet=str(self.root / 'Runtime/dotnet/dotnet.exe'), server=str(self.root / 'Server/S7Patcher.dll'),
                launch_game=True, local_connect_probe=True, choose_graphics=False, game_startup=self.started,
                **(dict(renderer=('on12', self.session)) if self.session else {})))
        except Exception as error:
            cause = error.__cause__
            self.error = f'{type(error).__name__}: {error}' + (f' <- {type(cause).__name__}: {cause}' if cause else '')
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
        self.bridge = Bridge(self.case)
        self.start.start()
        try:
            wait_until(lambda: (self.case / 'owned.private.json').exists(), 90, 'game process', abort=self.ended)
            wait_until(lambda: self.bridge.inject(self.work / BRIDGE_BUILD), 90, 'bridge injection', poll=1, abort=self.ended)
            wait_until(lambda: (self.bridge.live() or {}).get('state_present'), 90, 'UI Lua state', abort=self.ended)
            on12_background_pacing.set_background_pacing(self.case, True)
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
    def call(self, code):
        """Bridge call; its answer file can be locked for a moment, which must not repeat the chunk."""
        for attempt in range(3):
            try:
                return self.bridge.call(code)
            except PermissionError:
                if attempt == 2:
                    raise
                time.sleep(0.05)

    def query(self, code):
        return self.bridge.query(code)

    # -- world -----------------------------------------------------------
    def load(self, slot, stop_turn):
        """Load a save, take over the camera and pause at one fixed simulation turn."""
        if self.save == slot:
            return
        self.bridge.call(f'state.restartWithSaveGame({int(slot)}) return true')
        first = None
        deadline = time.monotonic() + 180
        while first is None:
            if time.monotonic() > deadline or self.ended():
                raise TimeoutError(f'Save {slot} did not open.')
            try:
                # The old state answers until the reload; a loaded world has a camera and a running turn.
                first = self.bridge.call(f'''
                    if not ({WORLD_OPEN}) then return nil end
                    {CAMERA}
                    weplayBench.stop = {int(stop_turn)}
                    return Game.GetCurrentTurn()''')
            except (TimeoutError, LuaError, OSError):
                pass
            time.sleep(0.1)
        self.save = slot
        self.report.setdefault('worlds', []).append(dict(slot=slot, first_turn=first, stop_turn=stop_turn))

    def wait_paused(self):
        turn = wait_until(lambda: self.bridge.eval('weplayBench.stopped'), 120, 'fixed turn', poll=0.2, abort=self.ended)
        self.report['worlds'][-1]['paused_turn'] = turn
        return turn

    def world_open(self):
        return self.bridge.eval(WORLD_OPEN) is True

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
        self.call(f"weplayBench.mode = 'still' weplayBench.set({lua(pose)}) return true")

    def path(self, start, end, frames, repeat=False):
        """Move linearly by one fixed step per game frame; repeat runs back and forth."""
        self.call(f"local b = weplayBench b.from, b.to, b.count = {lua(start)}, {lua(end)}, {int(frames)} "
                  f"b.first = b.frame b.mode = '{'repeat' if repeat else 'once'}' return true")

    def position(self):
        """Camera as the engine reports it: position and look-at point."""
        value = self.query('local a, b, c = GUI.GetCamTranslation() local d, e, f = GUI.GetCamLookAt() return {a, b, c, d, e, f}')
        return [value[str(n)] for n in range(1, 7)] if isinstance(value, dict) else value
