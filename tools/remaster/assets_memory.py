r"""Address space, video memory and loaded textures of one running big save (docs/REMASTER-ASSETS.md).

    python tools/remaster/lease.py run --holder T1 -- python tools/remaster/assets_memory.py \
        --output <main>/work/remaster/T1/memory-01 --bundle <main>/work/sg24 --payload <On12 payload> --work <main>/work --save 30

Starts the test copy like tools/graphics_lab/s7_fg_cadence.py and only reads
the process: memory map, GPU counters and the engine's texture objects. The
numbers are observations; nothing here stops a run.
"""
import argparse
import ctypes as c
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import time
from ctypes import wintypes as w
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / 'tools/graphics_lab'), str(ROOT / 'tools/lan')]
MIB = 1048576
# vBase90.dll: the two virtual tables of VTextureObject (constructor at RVA 0x7e3d0).
TABLES = 0xce5a0, 0xce598
ZOOM = (3, 6, 9, 11, 13)

k = c.WinDLL('kernel32', use_last_error=True)


class Region(c.Structure):
    _fields_ = [('base', c.c_uint64), ('allocation', c.c_uint64), ('initial', w.DWORD), ('_1', w.DWORD), ('size', c.c_uint64),
                ('state', w.DWORD), ('protect', w.DWORD), ('type', w.DWORD), ('_2', w.DWORD)]


class Module(c.Structure):
    _fields_ = [('size', w.DWORD), ('id', w.DWORD), ('pid', w.DWORD), ('usage', w.DWORD), ('process_usage', w.DWORD), ('base', c.c_void_p),
                ('length', w.DWORD), ('handle', w.HMODULE), ('name', c.c_wchar * 256), ('path', c.c_wchar * 260)]


k.OpenProcess.restype = k.CreateToolhelp32Snapshot.restype = w.HANDLE
k.VirtualQueryEx.argtypes = [w.HANDLE, c.c_void_p, c.c_void_p, c.c_size_t]
k.VirtualQueryEx.restype = c.c_size_t
k.ReadProcessMemory.argtypes = [w.HANDLE, c.c_void_p, c.c_void_p, c.c_size_t, c.POINTER(c.c_size_t)]
k.CloseHandle.argtypes = [w.HANDLE]
k.Module32FirstW.argtypes = k.Module32NextW.argtypes = [w.HANDLE, c.POINTER(Module)]


def summarize(regions, limit=1 << 32):
    """regions: (base, size, state, type) in address order; sums in MiB."""
    free = [size for base, size, state, _ in regions if state == 0x10000 and base < limit]
    kinds = {0x20000: 'private', 0x40000: 'mapped', 0x1000000: 'image'}
    out = dict(free=sum(free) / MIB, largest_free=max(free, default=0) / MIB, free_blocks_over_16=sum(size >= 16 * MIB for size in free),
               free_in_blocks_over_1=sum(size for size in free if size >= MIB) / MIB)
    for code, name in kinds.items():
        out[f'{name}_committed'] = sum(r[1] for r in regions if r[3] == code and r[2] == 0x1000) / MIB
        out[f'{name}_reserved'] = sum(r[1] for r in regions if r[3] == code and r[2] == 0x2000) / MIB
    return {name: round(value, 1) for name, value in out.items()}


class Process:
    def __init__(self, pid):
        self.pid, self.handle = pid, k.OpenProcess(0x0410, False, pid)  # query, read
        if not self.handle:
            raise c.WinError(c.get_last_error())

    def regions(self):
        at, info, out = 0, Region(), []
        while at < 1 << 32 and k.VirtualQueryEx(self.handle, at, c.byref(info), c.sizeof(info)):
            size = min(info.size, (1 << 32) - info.base)
            out.append((info.base, size, info.state, info.type, info.protect))
            at = info.base + info.size
        return out

    def memory(self):
        return summarize([r[:4] for r in self.regions()])

    def read(self, address, size):
        data, done = c.create_string_buffer(size), c.c_size_t()
        k.ReadProcessMemory(self.handle, address, data, size, c.byref(done))
        return data.raw[:done.value]

    def module(self, name):
        shot = k.CreateToolhelp32Snapshot(0x18, self.pid)
        entry, found = Module(size=c.sizeof(Module)), None
        more = k.Module32FirstW(shot, c.byref(entry))
        while more:
            if entry.name.lower() == name:
                found = entry.base, entry.path
            more = k.Module32NextW(shot, c.byref(entry))
        k.CloseHandle(shot)
        return found

    def textures(self):
        """Loaded VTextureObjects: file name, size, levels, whether a D3D texture exists."""
        base, path = self.module('vbase90.dll')
        main, second = (struct.pack('<I', base + t) for t in TABLES)
        found = {}
        for start, size, state, kind, protect in self.regions():
            if state != 0x1000 or kind != 0x20000 or protect not in (4, 0x40):
                continue
            for offset in range(0, size, 16 * MIB):
                data = self.read(start + offset, min(16 * MIB + 256, size - offset))
                at = data.find(main)
                while 0 <= at <= len(data) - 0x58:
                    if at % 4 == 0 and data[at + 8:at + 12] == second:
                        flags, name, width, height = struct.unpack_from('<IIxxxxxxxxxxxxxxxxxxxxxxxxHH', data, at + 0x14)
                        device = struct.unpack_from('<I', data, at + 0x54)[0]
                        found[start + offset + at] = [self.read(name, 300).split(b'\0')[0].decode('latin1') if name else '', width, height, data[at + 0x3d], data[at + 0x3f], data[at + 0x3c], flags & 0xffff, bool(device)]
                    at = data.find(main, at + 4)
        return dict(module_sha256=hashlib.sha256(Path(path).read_bytes()).hexdigest(), objects=sorted(found.values()))

    def video(self):
        """Dedicated and shared video memory of the process, from the Windows GPU counters."""
        script = (f"(Get-Counter '\\GPU Process Memory(pid_{self.pid}_*)\\Dedicated Usage','\\GPU Process Memory(pid_{self.pid}_*)\\Shared Usage').CounterSamples"
                  " | ForEach-Object { $_.Path.Split('\\')[-1] + '=' + [string][long]$_.CookedValue }")
        text = subprocess.run(['powershell.exe', '-NoProfile', '-Command', script], capture_output=True, text=True, timeout=60).stdout
        out = {}
        for line in text.splitlines():
            name, _, value = line.rpartition('=')
            if value.strip().isdigit():
                out[name.strip()] = round(out.get(name.strip(), 0) + int(value) / MIB, 1)
        return out


def picture(pid, path):
    """The window's area of the desktop, to see that the world is really open."""
    from PIL import ImageGrab
    user, found = c.WinDLL('user32'), []

    @c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    def visit(window, _):
        owner = w.DWORD()
        user.GetWindowThreadProcessId(window, c.byref(owner))
        rect = w.RECT()
        if owner.value == pid and user.IsWindowVisible(window) and user.GetWindowRect(window, c.byref(rect)):
            found.append(((rect.right - rect.left) * (rect.bottom - rect.top), window))
        return True
    user.EnumWindows(visit, 0)
    ImageGrab.grab(window=max(found)[1]).save(path) if found else None


CAMERA = '''local w, h = system.getScreenSize()
local out = {level = focalizer.level, mode = focalizer.mode, screen = {w, h}, points = {}}
for _, name in pairs({'position', 'lookAt'}) do local v = camera[name]; if type(v) == 'table' then out[name] = {v.x, v.y, v.z} end end
for i, p in pairs({{.5, .5}, {.55, .5}, {.5, .55}, {.5, .9}, {.55, .9}}) do local x, y, z = terrain.toWorld(w * p[1], h * p[2]); out.points[i] = {x or 0, y or 0, z or 0} end
return out'''


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--output', type=Path, required=True, help='fresh case directory below --work')
    parser.add_argument('--bundle', type=Path, required=True)
    parser.add_argument('--payload', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True, help='private work folder of the main checkout')
    parser.add_argument('--save', type=int, default=68)
    parser.add_argument('--size', type=int, nargs=2, default=(1280, 720))
    args = parser.parse_args(argv)
    root, case, work = args.bundle.resolve(), args.output.resolve(), args.work.resolve()
    if work not in case.parents or case.exists() or work not in root.parents:
        parser.error('Use a test copy and a fresh case directory below --work.')
    import launch_local
    import platform_standalone
    from tools.graphics_lab import s7_fg_cadence as lab
    launch_local.verify_bundle(root)
    executable = platform_standalone.load(root)[1]
    if subprocess.run([str(root / platform_standalone.POLICY_FILE), 'check', str(executable)], capture_output=True, timeout=15).returncode:
        parser.error('The copy has no network filter; this tool never asks for elevation.')
    d3d9 = root / 'Base/Bin/d3d9.dll'
    before_dll = hashlib.sha256(d3d9.read_bytes()).hexdigest()
    case.mkdir(parents=True)
    shutil.copytree(root / 'LocalData/ProfileRoot', case / 'profile-backup')
    before = lab.profile_state(root)
    report = dict(format='s7-asset-memory-v1', save=args.save, size=list(args.size), samples=[])
    game = lab.Game(root, args.payload.resolve(), case, tuple(args.size), 'quality', 60)
    started, process = time.monotonic(), None
    game.start()
    ended = lambda: not game.is_alive()
    bridge = lab.Bridge(case)

    def sample(name, textures=False):
        row = dict(name=name, seconds=round(time.monotonic() - started, 1), **process.memory())
        if textures:
            row['video'] = process.video()
            found = process.textures()
            report['vbase_sha256'] = found['module_sha256']
            (case / f'textures-{name}.private.json').write_text(json.dumps(found['objects']))
            row['texture_objects'] = len(found['objects'])
        report['samples'].append(row)
        print(json.dumps(row), flush=True)

    try:
        lab.wait_until(lambda: (case / 'owned.private.json').exists(), 90, 'game process', abort=ended)
        process = Process(game.pid)
        lab.wait_until(lambda: bridge.inject(work / 'lua-bridge-build-20261201-claude-05'), 90, 'bridge injection', poll=2, abort=ended)
        lab.wait_until(lambda: (bridge.live() or {}).get('state_present'), 90, 'UI Lua state', abort=ended)
        lab.on12_background_pacing.set_background_pacing(case, True)
        lab.wait_until(lambda: bridge.eval('state.currentMode == 1 and focalizer.created == true', 5), 90, 'main menu', poll=1, abort=ended)
        sample('menu')
        bridge.load_save(args.save)
        lab.wait_until(lambda: lab.world_open(bridge), 90, 'open world (no message box, play camera active)', poll=1, abort=ended)
        sample('opened')
        report['texture_quality'] = lab.answer(bridge, 'return {q = UI.GfxGetActiveOptionValue(UI.GfxOptions.TextureQuality)}')
        time.sleep(30)
        home = lab.answer(bridge, 'local x, y = terrain.getSize(); return {x = focalizer.lookAt.x, y = focalizer.lookAt.y, w = x, h = y}')
        report['map_size'] = [home['w'], home['h']]
        for level in ZOOM:
            lab.answer(bridge, f'focalizer.level = {level} focalizer.levelBackup = {level} focalizer.setLookAt({home["x"]:.0f}, {home["y"]:.0f}) return true')
            time.sleep(12)
            report.setdefault('camera', {})[level] = lab.answer(bridge, CAMERA)
            picture(game.pid, case / f'zoom-{level}.png')
            sample(f'zoom-{level}', textures=True)
        # A tour close to the ground asks for the finest levels everywhere.
        lab.answer(bridge, 'focalizer.level = 9 focalizer.levelBackup = 9 return true')
        for step in range(16):
            x, y = home['w'] * (.2 + .2 * (step % 4)), home['h'] * (.2 + .2 * (step // 4))
            lab.answer(bridge, f'focalizer.setLookAt({x:.0f}, {y:.0f}) return true')
            time.sleep(4)
            sample(f'tour-{step}')
        sample('after-tour', textures=True)
        report['open_at_end'] = bool(lab.world_open(bridge))
        report['live'] = {name: value for name, value in lab.live(game.session.directory).items() if 'memory' in name or 'width' in name or 'height' in name}
    except Exception as error:
        report['error'] = f'{type(error).__name__}: {error}'
        print(report['error'], flush=True)
    finally:
        if game.is_alive() and game.pid:
            try:
                bridge.quit()
            except Exception as error:
                report['quit_error'] = f'{type(error).__name__}: {error}'
        game.join(60)
        rows = [r for r in report['samples'] if r['name'] != 'menu']
        if rows:
            report['least'] = {name: min(r[name] for r in rows) for name in ('free', 'largest_free')}
        report.update(exit_code=game.code, launch_error=game.error, still_running=game.is_alive(), d3d9_restored=hashlib.sha256(d3d9.read_bytes()).hexdigest() == before_dll, d3d9_sha256=before_dll)
        if not game.is_alive():
            after = lab.profile_state(root)
            report['profile_changes'] = sorted(n for n in {*before, *after} if before.get(n) != after.get(n))
        (case / 'memory.json').write_text(json.dumps(report, indent=2))
    print(json.dumps({n: v for n, v in report.items() if n not in ('samples', 'camera')}), flush=True)
    return 1 if 'error' in report else 0


if __name__ == '__main__':
    sys.exit(main())
