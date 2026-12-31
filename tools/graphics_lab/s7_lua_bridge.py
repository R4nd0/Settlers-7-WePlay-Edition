"""Drive an owned S7 lab client through its own UI Lua state, without input.

Loads WePlayLuaBridgeLab.dll (native/lua_bridge_lab.cpp) into the recorded,
isolated Ubisoft History lab client of one case, using the executable's own
LoadLibraryW/GetProcAddress imports from a tiny remote x86 stub. The bridge
then runs Lua chunks between two frames in the UI "LocalState" and answers
through files in the case directory.

    python -m tools.graphics_lab.s7_lua_bridge <case> inject <bridge-build-dir>
    python -m tools.graphics_lab.s7_lua_bridge <case> eval "Game.InMapMode()"
    python -m tools.graphics_lab.s7_lua_bridge <case> query "return {a=1}"
    python -m tools.graphics_lab.s7_lua_bridge <case> shutdown <bridge-build-dir>

Only the case's recorded process (PID, creation time, path, SHA-256) is
touched. Lua runs in the real game; anything it calls has real effects.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
import os
from pathlib import Path
import struct
import time

from .on12_background_pacing import GOLD_SHA256, STEAM_HISTORY_SHA256, UBISOFT_HISTORY_SHA256, _creation, _need, _read, k

# Per image: the executable's own LoadLibraryW / GetProcAddress import slots
# used by the remote stub. Steam's come from its decoded in-memory image.
EDITIONS = {
    UBISOFT_HISTORY_SHA256: ('history-ubisoft', 0x1051218, 0x1051194),
    STEAM_HISTORY_SHA256: ('history-steam', 0x104F208, 0x104F0B4),
    GOLD_SHA256: ('gold', 0xEBF14C, 0xEBF124),
}
IAT_LOAD_LIBRARY_W, IAT_GET_PROC_ADDRESS = EDITIONS[UBISOFT_HISTORY_SHA256][1:]
DLL_NAME = 'WePlayLuaBridgeLab.dll'
INITIALIZE = b'_WePlayLuaBridgeInitialize@4\0'
SHUTDOWN = b'_WePlayLuaBridgeShutdown@4\0'
CONFIG_SIZE = 532
REQUEST = struct.Struct('<4sIII')
RESPONSE = struct.Struct('<4sIIiII')
TYPES = {0: 'nil', 1: 'boolean', 2: 'number', 3: 'string', 4: 'other'}
STATUS = {0: 'ok', 1: 'yield', 2: 'runtime-error', 3: 'syntax-error', 4: 'memory-error', 5: 'handler-error',
          -1: 'no-ui-state', -2: 'reload-pending', -3: 'bad-request', -4: 'stack-imbalance'}
INIT_RESULTS = {1: 'installed', 2: 'already-initialized', 3: 'bad-config', 4: 'image-guards-differ',
                5: 'peekmessage-slot-changed', 6: 'protection-failure'}

for name, args, result in (
    ('VirtualAllocEx', [w.HANDLE, w.LPVOID, c.c_size_t, w.DWORD, w.DWORD], w.LPVOID),
    ('VirtualFreeEx', [w.HANDLE, w.LPVOID, c.c_size_t, w.DWORD], w.BOOL),
    ('CreateRemoteThread', [w.HANDLE, w.LPVOID, c.c_size_t, w.LPVOID, w.LPVOID, w.DWORD, c.POINTER(w.DWORD)], w.HANDLE),
    ('WaitForSingleObject', [w.HANDLE, w.DWORD], w.DWORD),
):
    fn = getattr(k, name)
    fn.argtypes, fn.restype = args, result

# Lua prelude for query(): encode a value as JSON text (bounded depth/size).
JSON_PRELUDE = r'''
local function __s7enc(v, d)
  local t = type(v)
  if t == 'nil' then return 'null'
  elseif t == 'boolean' then return tostring(v)
  elseif t == 'number' then
    if v ~= v or v == math.huge or v == -math.huge then return '"' .. tostring(v) .. '"' end
    return string.format('%.17g', v)
  elseif t == 'string' then
    return '"' .. (string.gsub(v, '[%c"\\\128-\255]', function(ch) return string.format('\\u%04x', string.byte(ch)) end)) .. '"'
  elseif t == 'table' then
    if d > 5 then return '"<table>"' end
    local parts, n = {}, 0
    for key, value in pairs(v) do
      n = n + 1
      if n > 400 then parts[#parts + 1] = '"<more>":true' break end
      parts[#parts + 1] = __s7enc(tostring(key), 0) .. ':' .. __s7enc(value, d + 1)
    end
    return '{' .. table.concat(parts, ',') .. '}'
  end
  return '"<' .. t .. '>"'
end
'''


class LuaError(RuntimeError):
    pass


def assemble_stub(code_base, data_base, export_offset, config_offset, load_library=IAT_LOAD_LIBRARY_W,
                  get_proc_address=IAT_GET_PROC_ADDRESS):
    """x86 thread routine: LoadLibraryW(path) -> GetProcAddress -> export(config)."""
    def u32(v):
        return struct.pack('<I', v & 0xffffffff)
    def status(value):
        return b'\xc7\x05' + u32(data_base) + u32(value) + b'\x33\xc0\xc2\x04\x00'
    head = (b'\x68' + u32(data_base + 16) + b'\xff\x15' + u32(load_library) + b'\x85\xc0' + b'\x0f\x84' + b'FAIL1')
    middle = (b'\x68' + u32(data_base + export_offset) + b'\x50' + b'\xff\x15' + u32(get_proc_address)
              + b'\x85\xc0' + b'\x0f\x84' + b'FAIL2')
    tail = (b'\x68' + u32(data_base + config_offset) + b'\xff\xd0' + b'\xa3' + u32(data_base + 4) + status(3))
    fail1, fail2 = status(1), status(2)
    body_len = len(head) - 5 + 4 + len(middle) - 5 + 4 + len(tail)
    start_fail1 = body_len
    start_fail2 = start_fail1 + len(fail1)
    after_head = len(head) - 5 + 4
    after_middle = after_head + len(middle) - 5 + 4
    head = head.replace(b'FAIL1', u32(start_fail1 - after_head))
    middle = middle.replace(b'FAIL2', u32(start_fail2 - after_middle))
    code = head + middle + tail + fail1 + fail2
    if len(code) != start_fail2 + len(fail2):
        raise AssertionError('stub layout')
    return code


class Bridge:
    def __init__(self, case):
        self.case = Path(case).resolve()
        self.last_number = 0

    # -- owned process --------------------------------------------------
    def _open(self, access):
        if (self.case / 'result.private.json').exists():
            raise ValueError('This game case has already ended.')
        owned = json.loads((self.case / 'owned.private.json').read_text())
        if owned['sha256'] not in EDITIONS:
            raise ValueError('Only Ubisoft History, Steam History or Gold lab clients are supported.')
        if hashlib.sha256(Path(owned['path']).read_bytes()).hexdigest() != owned['sha256']:
            raise ValueError('The lab executable changed on disk.')
        handle = k.OpenProcess(access, False, owned['pid'])
        _need(handle)
        try:
            path, size = c.create_unicode_buffer(32768), w.DWORD(32768)
            _need(k.QueryFullProcessImageNameW(handle, 0, path, c.byref(size)))
            creation = _creation(handle)
            parent_record = self.case / 'on12-reconstruction-parent.private.json'
            if parent_record.exists():
                if json.loads(parent_record.read_text())['source']['creation'] != creation:
                    raise ValueError('Owned process creation time differs.')
            if Path(path.value) != Path(owned['path']):
                raise ValueError('Owned process image path differs.')
            header = _read(handle, 0x400000, 0x400)
            pe = struct.unpack_from('<I', header, 0x3c)[0]
            if header[:2] != b'MZ' or header[pe:pe + 6] != b'PE\0\0\x4c\x01':
                raise ValueError('Unexpected in-memory image.')
            for slot in EDITIONS[owned['sha256']][1:]:
                if not 0x10000 <= struct.unpack('<I', _read(handle, slot, 4))[0] < 0xffff0000:
                    raise ValueError('Original kernel import slot changed.')
            return handle, owned
        except Exception:
            k.CloseHandle(handle)
            raise

    def _call_export(self, dll, export, config):
        dll = Path(dll).resolve()
        if dll.name != DLL_NAME:
            raise ValueError('Unexpected bridge DLL name.')
        handle, owned = self._open(0x043A)  # CREATE_THREAD|VM_OPERATION|VM_READ|VM_WRITE|QUERY_INFORMATION
        data_base = code_base = thread = None
        finished = False
        try:
            path = str(dll).encode('utf-16-le') + b'\0\0'
            export_offset, config_offset = 1104, 1168
            if 16 + len(path) > export_offset or len(config) > 8192 - config_offset:
                raise ValueError('Bridge path or config too long.')
            data = bytearray(8192)
            data[16:16 + len(path)] = path
            data[export_offset:export_offset + len(export)] = export
            data[config_offset:config_offset + len(config)] = config
            data_base = k.VirtualAllocEx(handle, None, 8192, 0x3000, 0x04)
            code_base = k.VirtualAllocEx(handle, None, 4096, 0x3000, 0x04)
            _need(data_base and code_base)
            if data_base >= 0xffffe000 or code_base >= 0xfffff000:
                raise RuntimeError('Remote allocation outside the x86 range.')
            stub = assemble_stub(code_base, data_base, export_offset, config_offset, *EDITIONS[owned['sha256']][1:])
            done = c.c_size_t()
            _need(k.WriteProcessMemory(handle, data_base, bytes(data), len(data), c.byref(done)))
            _need(k.WriteProcessMemory(handle, code_base, stub, len(stub), c.byref(done)))
            old = w.DWORD()
            _need(k.VirtualProtectEx(handle, code_base, 4096, 0x20, c.byref(old)))
            _need(k.FlushInstructionCache(handle, code_base, len(stub)))
            thread = k.CreateRemoteThread(handle, None, 0, code_base, None, 0, None)
            _need(thread)
            if k.WaitForSingleObject(thread, 8000) != 0:
                raise RuntimeError('Bridge initializer exceeded eight seconds.')
            finished = True
            stage, result = struct.unpack('<2I', _read(handle, data_base, 8))
            return dict(pid=owned['pid'], stage=stage, result=result)
        finally:
            if thread:
                k.CloseHandle(thread)
            if finished or thread is None:  # never free memory a stuck thread may execute
                for address in (code_base, data_base):
                    if address:
                        k.VirtualFreeEx(handle, address, 0, 0x8000)
            k.CloseHandle(handle)

    def inject(self, build):
        build = Path(build)
        manifest = json.loads((build / 'lua-bridge-build.json').read_text(encoding='utf-8-sig'))
        dll = build / DLL_NAME
        if hashlib.sha256(dll.read_bytes()).hexdigest() != manifest['files'][DLL_NAME]:
            raise ValueError('Bridge DLL differs from its build manifest.')
        directory = str(self.case).encode('utf-16-le')
        if len(directory) >= 520:
            raise ValueError('Case path too long for the bridge config.')
        config = struct.pack('<3I', CONFIG_SIZE, 1, 0) + directory.ljust(520, b'\0')
        outcome = self._call_export(dll, INITIALIZE, config)
        if outcome['stage'] != 3:
            raise RuntimeError(f'Bridge stub failed at stage {outcome["stage"]} (1=LoadLibrary, 2=GetProcAddress).')
        outcome['initialize'] = INIT_RESULTS.get(outcome['result'], outcome['result'])
        if outcome['result'] not in (1, 2):
            raise RuntimeError(f'Bridge refused installation: {outcome["initialize"]}')
        outcome['dll_sha256'] = manifest['files'][DLL_NAME]
        (self.case / 'lua-bridge-receipt.private.json').write_text(json.dumps(outcome, indent=2))
        return outcome

    def shutdown(self, build):
        outcome = self._call_export(Path(build) / DLL_NAME, SHUTDOWN, b'\0' * 4)
        outcome['shutdown'] = 'restored' if outcome['stage'] == 3 and outcome['result'] == 1 else 'failed'
        return outcome

    # -- requests -------------------------------------------------------
    def live(self):
        path = self.case / 'lua-bridge-live.private.json'
        for attempt in range(20):
            try:
                return json.loads(path.read_text()) if path.exists() else None
            except PermissionError:  # the bridge is replacing the file right now
                if attempt == 19:
                    raise
                time.sleep(.05)

    def _next_sequence(self):
        live = self.live() or {}
        used = [int(p.name.split('-')[2].split('.')[0]) for p in self.case.glob('lua-bridge-*.private.response')]
        request = self.case / 'lua-bridge.private.request'
        if request.exists():
            used.append(REQUEST.unpack_from(request.read_bytes())[2])
        # The game writes its state file after the answer, so the file can still name the number before. A number that was
        # already answered is ignored there: the caller would wait for nothing.
        self.last_number = max([live.get('last_sequence', 0), self.last_number, *used]) + 1
        return self.last_number

    def run(self, code, timeout=15.0):
        """Run one chunk; return dict(status, type, value) for its first result."""
        raw = code.encode('utf-8')
        sequence = self._next_sequence()
        request = self.case / 'lua-bridge.private.request'
        temporary = request.with_suffix('.tmp')
        temporary.write_bytes(REQUEST.pack(b'S7LB', 1, sequence, len(raw)) + raw)
        os.replace(temporary, request)
        response = self.case / f'lua-bridge-{sequence}.private.response'
        deadline = time.monotonic() + timeout
        while True:
            # The game may still be writing: the file is locked or short for a moment.
            try:
                blob = response.read_bytes()
                if len(blob) >= RESPONSE.size and len(blob) >= RESPONSE.size + RESPONSE.unpack_from(blob)[5]:
                    break
            except (FileNotFoundError, PermissionError):
                pass
            if time.monotonic() > deadline:
                raise TimeoutError(f'No bridge answer for request {sequence} (game busy, loading or bridge not installed).')
            if (self.case / 'result.private.json').exists():
                raise RuntimeError('The game case ended.')
            time.sleep(0.02)
        try:
            response.unlink()
        except PermissionError:
            pass  # its number is never used again
        request.unlink(missing_ok=True)  # the bridge stops polling an answered request
        magic, version, answered, status, kind, length = RESPONSE.unpack_from(blob)
        if magic != b'S7LR' or version != 1 or answered != sequence or len(blob) != RESPONSE.size + length:
            raise RuntimeError('Malformed bridge response.')
        payload = blob[RESPONSE.size:]
        base = kind & 0x7fffffff
        value = (None if base == 0 else payload == b'\1' if base == 1 else struct.unpack('<d', payload)[0] if base == 2
                 else payload.decode('utf-8', 'replace') if base == 3 else '<non-scalar>')
        return dict(sequence=sequence, status=STATUS.get(status, status), type=TYPES.get(base, base),
                    truncated=bool(kind & 0x80000000), value=value)

    def call(self, code, timeout=15.0):
        result = self.run(code, timeout)
        if result['status'] != 'ok':
            raise LuaError(f"{result['status']}: {result['value']}")
        return result['value']

    def eval(self, expression, timeout=15.0):
        return self.call('return ' + expression, timeout)

    def query(self, code, timeout=15.0):
        """Run a chunk whose return value is any Lua value; decode it as JSON."""
        wrapped = JSON_PRELUDE + 'return __s7enc((function()\n' + code + '\nend)(), 0)'
        text = self.call(wrapped, timeout)
        return json.loads(text)

    # -- game helpers (Ubisoft History UI scripts) -------------------------
    def in_map(self):
        return bool(self.eval('Game.InMapMode()'))

    def saves(self):
        """All saved games: [{slot, name, date, map}], newest slots first per range."""
        rows = self.query('''
            local out = {}
            local function scan(first, count)
              for _, e in pairs(Game.GetSaveGames(first, count)) do
                if e.date then out[#out + 1] = {slot = e.slot, name = e.name, date = e.date, map = e.map} end
              end
            end
            scan(0, 200)
            local a, b = Game.GetSaveGameSlotRangeMP()
            scan(a, b)
            return out''')
        return sorted(rows.values() if isinstance(rows, dict) else rows, key=lambda r: r['slot'])

    def load_save(self, name_or_slot, timeout=180.0):
        """Load a saved game through the original UI state and wait for map mode."""
        slot = name_or_slot if isinstance(name_or_slot, int) else None
        if slot is None:
            matches = [r['slot'] for r in self.saves() if r.get('name') == name_or_slot]
            if len(matches) != 1:
                raise ValueError(f'Save {name_or_slot!r} matched {len(matches)} entries.')
            slot = matches[0]
        if not self.eval(f'Game.SaveGameExists({int(slot)})'):
            raise ValueError(f'Save slot {slot} does not exist.')
        self.call(f'state.restartWithSaveGame({int(slot)}) return true')
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                if self.in_map():
                    return dict(slot=slot, in_map=True)
            except (TimeoutError, LuaError):
                pass  # the UI state is replaced while the map loads
            time.sleep(1.0)
        raise TimeoutError(f'Save slot {slot} did not reach map mode.')

    def quit(self):
        """Regular application exit through the original script API."""
        return self.call('system.exitApi() return true')

    def ui_tree(self, visible_only=True, limit=800):
        """Flat list of widgets under the desktop: id, parent, depth, name, text, flags."""
        rows = self.query(f'''
            local out, n = {{}}, 0
            -- This retail build rejects pcall ("Call to unsupported function")
            -- and the native child getter raises for non-frames. The tree is
            -- therefore built from each registered widget's own parent field.
            local children = {{}}
            for id, w in pairs(ui.widgetList) do
              if type(w) == 'table' and type(w.parent) == 'number' then
                local list = children[w.parent]
                if not list then list = {{}}; children[w.parent] = list end
                list[#list + 1] = id
              end
            end
            local function walk(id, parent, depth)
              if n >= {int(limit)} or not UI.WidgetIsValid(id) then return end
              local visible = UI.WidgetIsVisible(id)
              if {str(bool(visible_only)).lower()} and not visible then return end
              local w = ui.widgetList[id]
              n = n + 1
              out[n] = {{id = id, parent = parent, depth = depth, name = UI.WidgetGetName(id),
                        text = type(w) == 'table' and type(w.content) == 'string' and w.content ~= '' and w.content or nil,
                        visible = visible, enabled = UI.WidgetIsEnabled(id),
                        action = type(w) == 'table' and type(w.method) == 'function' or nil}}
              local list = children[id]
              if list then
                table.sort(list)
                for _, child in ipairs(list) do walk(child, id, depth + 1) end
              end
            end
            walk(desktop.frame, nil, 0)
            return out''', timeout=30.0)
        return list(rows.values()) if isinstance(rows, dict) else rows

    def find(self, text=None, name=None, visible_only=True):
        """Widgets whose label text or name contains the given substring (case-insensitive)."""
        needle_text, needle_name = (text or '').lower(), (name or '').lower()
        return [w for w in self.ui_tree(visible_only)
                if (not text or needle_text in (w.get('text') or '').lower())
                and (not name or needle_name in (w.get('name') or '').lower())]

    def activate(self, widget_id):
        """Run a button's own action (its registered method and parameter), as a click would."""
        return self.call(f'''
            local w = ui.widgetList[{int(widget_id)}]
            if type(w) ~= 'table' or type(w.method) ~= 'function' then error('widget has no action') end
            if not UI.WidgetIsVisible({int(widget_id)}) or not UI.WidgetIsEnabled({int(widget_id)}) then
              error('widget is hidden or disabled') end
            w.method(w.parameter)
            return true''')


def main(argv=None):
    parser = argparse.ArgumentParser(description='S7 laboratory Lua bridge client')
    parser.add_argument('case')
    sub = parser.add_subparsers(dest='command', required=True)
    for name in ('inject', 'shutdown'):
        sub.add_parser(name).add_argument('build')
    for name in ('eval', 'query', 'run'):
        sub.add_parser(name).add_argument('code')
    for name in ('live', 'saves', 'ui', 'quit', 'in-map'):
        sub.add_parser(name)
    sub.add_parser('load').add_argument('save', help='save name or slot number')
    find = sub.add_parser('find')
    find.add_argument('--text')
    find.add_argument('--name')
    sub.add_parser('activate').add_argument('widget', type=int)
    args = parser.parse_args(argv)
    bridge = Bridge(args.case)
    simple = {'saves': bridge.saves, 'ui': bridge.ui_tree, 'quit': bridge.quit, 'in-map': bridge.in_map}
    if args.command in simple:
        out = simple[args.command]()
    elif args.command == 'load':
        out = bridge.load_save(int(args.save) if args.save.isdigit() else args.save)
    elif args.command == 'find':
        out = bridge.find(args.text, args.name)
    elif args.command == 'activate':
        out = bridge.activate(args.widget)
    elif args.command == 'inject':
        out = bridge.inject(args.build)
    elif args.command == 'shutdown':
        out = bridge.shutdown(args.build)
    elif args.command == 'live':
        out = bridge.live()
    elif args.command == 'eval':
        out = bridge.eval(args.code)
    elif args.command == 'query':
        out = bridge.query(args.code)
    else:
        out = bridge.run(args.code)
    print(json.dumps(out, indent=2, ensure_ascii=False))


if __name__ == '__main__':
    main()
