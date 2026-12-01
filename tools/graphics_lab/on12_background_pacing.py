"""Disable or restore S7's inactive-window frame sleep in one owned lab client.

The Ubisoft History image tests the application's inactive flag at 53AC39.
WM_ACTIVATE(inactive), WM_KILLFOCUS and WM_MOUSELEAVE set that flag through
53AFD0. In single-player mode the per-frame consumer then calls Sleep(50), so
an unfocused or mouse-less window loses roughly 50 ms per frame. The patch
turns only the consumer's JE at 53AC40 into JMP, i.e. the exact continuation
the focused path already takes. Focus events and the flag itself are unchanged.

This is the same edit the production adapter installs (offline_bootstrap.cpp,
BackgroundPacingPatch). This lab tool exists so the running, owned test copy
can be measured without rebuilding its loader. It refuses any process whose
PID, creation time, image path or SHA-256 differs from the case record, and
any image whose surrounding original bytes differ.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
import hashlib
import json
from pathlib import Path

UBISOFT_HISTORY_SHA256 = '4ef51632a8a193050ebe8ef3f3fe38a9b240b4aa57ff62a4f381bc0f539df64f'
STEAM_HISTORY_SHA256 = '8349ae6523dfb5c54feaaa61370ec65708d2cde6d1063c1c9cfbe030b2aab410'
GOLD_SHA256 = '76ae5c8a9f74d997a662d347803398cf39ea034e5344725c0ccb0a1ea94bf5ab'
PREFERRED_BASE = 0x400000
# Per image: flag test address and the verified bytes from the flag test up to
# and including the Sleep import operand. Steam's are from the decoded image.
EDITIONS = {
    UBISOFT_HISTORY_SHA256: ('history-ubisoft', 0x53AC39, bytes.fromhex(
        '80b99600000000742f8b45d080783400751483790401750e8b472c48a8017506c645de01eb1283790400c645de0075086a32ff1588120501')),
    STEAM_HISTORY_SHA256: ('history-steam', 0x53A229, bytes.fromhex(
        '80b99600000000742f8b45d080783400751483790401750e8b472c48a8017506c645de01eb1283790400c645de0075086a32ff1578f20401')),
    GOLD_SHA256: ('gold', 0x5A6967, bytes.fromhex(
        '80be9600000000743680'
        '7b3400751d837e040175178b4f2c49f6c101750ec6442411'
        '01eb1ac6442413'
        '00ebb3837e0400c64424110075086a32ff156cf0eb00')),
}
GUARD_VA, GUARD = EDITIONS[UBISOFT_HISTORY_SHA256][1:]  # backwards-compatible names
BRANCH_OFFSET = 7  # flag test is 7 bytes; the JE follows
ORIGINAL, PATCHED = 0x74, 0xEB

k = c.WinDLL('kernel32', use_last_error=True)
for name, args, result in (
    ('OpenProcess', [w.DWORD, w.BOOL, w.DWORD], w.HANDLE),
    ('CloseHandle', [w.HANDLE], w.BOOL),
    ('QueryFullProcessImageNameW', [w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD)], w.BOOL),
    ('GetProcessTimes', [w.HANDLE] + [c.POINTER(w.FILETIME)] * 4, w.BOOL),
    ('ReadProcessMemory', [w.HANDLE, w.LPCVOID, w.LPVOID, c.c_size_t, c.POINTER(c.c_size_t)], w.BOOL),
    ('WriteProcessMemory', [w.HANDLE, w.LPVOID, w.LPCVOID, c.c_size_t, c.POINTER(c.c_size_t)], w.BOOL),
    ('VirtualProtectEx', [w.HANDLE, w.LPVOID, c.c_size_t, w.DWORD, c.POINTER(w.DWORD)], w.BOOL),
    ('FlushInstructionCache', [w.HANDLE, w.LPCVOID, c.c_size_t], w.BOOL),
    ('K32EnumProcessModules', [w.HANDLE, c.POINTER(w.HMODULE), w.DWORD, c.POINTER(w.DWORD)], w.BOOL),
):
    fn = getattr(k, name)
    fn.argtypes, fn.restype = args, result


def _need(ok):
    if not ok:
        raise c.WinError(c.get_last_error())


def _creation(handle):
    t = [w.FILETIME() for _ in range(4)]
    _need(k.GetProcessTimes(handle, *(c.byref(x) for x in t)))
    return t[0].dwLowDateTime | t[0].dwHighDateTime << 32


def _read(handle, address, size):
    buffer, done = (c.c_ubyte * size)(), c.c_size_t()
    _need(k.ReadProcessMemory(handle, address, buffer, size, c.byref(done)))
    if done.value != size:
        raise OSError('Short process read')
    return bytes(buffer)


def set_background_pacing(case, full_speed):
    """Return a receipt; full_speed=True removes the inactive Sleep(50)."""
    case = Path(case)
    if (case / 'result.private.json').exists():
        raise ValueError('This game case has already ended.')
    owned = json.loads((case / 'owned.private.json').read_text())
    # The creation-time record appears only once the scene is warm; before
    # that, PID, image path and SHA-256 from the launcher's record identify it.
    parent_path = case / 'on12-reconstruction-parent.private.json'
    parent = json.loads(parent_path.read_text())['source'] if parent_path.exists() else None
    if owned['sha256'] not in EDITIONS or (parent and parent['pid'] != owned['pid']):
        raise ValueError('Only a recorded Ubisoft History, Steam History or Gold lab client is supported.')
    if hashlib.sha256(Path(owned['path']).read_bytes()).hexdigest() != owned['sha256']:
        raise ValueError('The lab executable changed on disk.')
    edition, guard_va, guard = EDITIONS[owned['sha256']]
    handle = k.OpenProcess(0x0438, False, owned['pid'])  # VM_OPERATION|VM_READ|VM_WRITE|QUERY_INFORMATION
    _need(handle)
    try:
        path, size = c.create_unicode_buffer(32768), w.DWORD(32768)
        _need(k.QueryFullProcessImageNameW(handle, 0, path, c.byref(size)))
        if Path(path.value) != Path(owned['path']) or (parent and _creation(handle) != parent['creation']):
            raise ValueError('Owned process identity mismatch.')
        modules, needed = (w.HMODULE * 1)(), w.DWORD()
        _need(k.K32EnumProcessModules(handle, modules, c.sizeof(modules), c.byref(needed)))
        base = modules[0] or 0
        address = base + guard_va - PREFERRED_BASE
        current = _read(handle, address, len(guard))
        state = current[BRANCH_OFFSET]
        if current[:BRANCH_OFFSET] != guard[:BRANCH_OFFSET] or current[BRANCH_OFFSET + 1:] != guard[BRANCH_OFFSET + 1:] \
                or state not in (ORIGINAL, PATCHED):
            raise ValueError('Inactive-pacing callsite differs from the verified image.')
        wanted = PATCHED if full_speed else ORIGINAL
        if state != wanted:
            target, old, done = address + BRANCH_OFFSET, w.DWORD(), c.c_size_t()
            _need(k.VirtualProtectEx(handle, target, 1, 0x40, c.byref(old)))
            try:
                _need(k.WriteProcessMemory(handle, target, bytes([wanted]), 1, c.byref(done)))
            finally:
                restored = w.DWORD()
                _need(k.VirtualProtectEx(handle, target, 1, old.value, c.byref(restored)))
            _need(k.FlushInstructionCache(handle, target, 1))
        after = _read(handle, address, len(guard))
        if after[BRANCH_OFFSET] != wanted or after[:BRANCH_OFFSET] != guard[:BRANCH_OFFSET]:
            raise ValueError('Patch did not verify.')
        return dict(format='s7-background-pacing-v1', edition=edition, pid=owned['pid'], module_base=hex(base),
                    callsite=hex(guard_va + BRANCH_OFFSET), before=hex(state), after=hex(after[BRANCH_OFFSET]),
                    full_speed_when_inactive=full_speed)
    finally:
        k.CloseHandle(handle)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('case')
    parser.add_argument('--restore', action='store_true', help='Restore the original inactive Sleep(50).')
    a = parser.parse_args()
    print(json.dumps(set_background_pacing(a.case, not a.restore)))
