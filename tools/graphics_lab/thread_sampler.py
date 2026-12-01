"""Sample where the owned lab client's render and worker threads spend wall time.

Read-only diagnostic for one running case: each sample briefly suspends one
thread, reads its x86 context and the top of its stack, and resumes it. The
instruction pointer and the first return addresses found on the stack are
attributed to loaded modules (module + RVA). Waiting threads show up inside
ntdll/kernelbase with the calling game/runtime frame as the first return
address outside system modules.

    python -m tools.graphics_lab.thread_sampler <case> [--samples 300] [--seconds 10]
"""
import argparse
import collections
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import struct
import time

k = c.WinDLL('kernel32', use_last_error=True)
psapi = c.WinDLL('psapi', use_last_error=True)


class WOW64_FLOATING_SAVE_AREA(c.Structure):
    _fields_ = [('ControlWord', w.DWORD), ('StatusWord', w.DWORD), ('TagWord', w.DWORD), ('ErrorOffset', w.DWORD),
                ('ErrorSelector', w.DWORD), ('DataOffset', w.DWORD), ('DataSelector', w.DWORD),
                ('RegisterArea', c.c_ubyte * 80), ('Cr0NpxState', w.DWORD)]


class WOW64_CONTEXT(c.Structure):
    _fields_ = [('ContextFlags', w.DWORD), ('Dr0', w.DWORD), ('Dr1', w.DWORD), ('Dr2', w.DWORD), ('Dr3', w.DWORD),
                ('Dr6', w.DWORD), ('Dr7', w.DWORD), ('FloatSave', WOW64_FLOATING_SAVE_AREA), ('SegGs', w.DWORD),
                ('SegFs', w.DWORD), ('SegEs', w.DWORD), ('SegDs', w.DWORD), ('Edi', w.DWORD), ('Esi', w.DWORD),
                ('Ebx', w.DWORD), ('Edx', w.DWORD), ('Ecx', w.DWORD), ('Eax', w.DWORD), ('Ebp', w.DWORD),
                ('Eip', w.DWORD), ('SegCs', w.DWORD), ('EFlags', w.DWORD), ('Esp', w.DWORD), ('SegSs', w.DWORD),
                ('ExtendedRegisters', c.c_ubyte * 512)]


class MODULEINFO(c.Structure):
    _fields_ = [('lpBaseOfDll', c.c_void_p), ('SizeOfImage', w.DWORD), ('EntryPoint', c.c_void_p)]


WOW64_CONTEXT_CONTROL_INTEGER = 0x00010000 | 0x1 | 0x2
SYSTEM = {'ntdll.dll', 'kernelbase.dll', 'kernel32.dll', 'win32u.dll', 'user32.dll', 'ucrtbase.dll', 'msvcrt.dll',
          'msvcp140.dll', 'vcruntime140.dll', 'combase.dll', 'rpcrt4.dll', 'sechost.dll', 'gdi32.dll', 'gdi32full.dll'}

for name, args, result in (
    ('OpenProcess', [w.DWORD, w.BOOL, w.DWORD], w.HANDLE), ('OpenThread', [w.DWORD, w.BOOL, w.DWORD], w.HANDLE),
    ('CloseHandle', [w.HANDLE], w.BOOL), ('SuspendThread', [w.HANDLE], w.DWORD), ('ResumeThread', [w.HANDLE], w.DWORD),
    ('Wow64SuspendThread', [w.HANDLE], w.DWORD), ('Wow64GetThreadContext', [w.HANDLE, c.POINTER(WOW64_CONTEXT)], w.BOOL),
    ('GetProcessIdOfThread', [w.HANDLE], w.DWORD),
    ('ReadProcessMemory', [w.HANDLE, w.LPCVOID, w.LPVOID, c.c_size_t, c.POINTER(c.c_size_t)], w.BOOL)):
    fn = getattr(k, name)
    fn.argtypes, fn.restype = args, result
psapi.EnumProcessModulesEx.argtypes = [w.HANDLE, c.POINTER(w.HMODULE), w.DWORD, c.POINTER(w.DWORD), w.DWORD]
psapi.GetModuleInformation.argtypes = [w.HANDLE, w.HMODULE, c.POINTER(MODULEINFO), w.DWORD]
psapi.GetModuleBaseNameW.argtypes = [w.HANDLE, w.HMODULE, w.LPWSTR, w.DWORD]


def modules(process):
    handles, needed = (w.HMODULE * 1024)(), w.DWORD()
    if not psapi.EnumProcessModulesEx(process, handles, c.sizeof(handles), c.byref(needed), 0x01):  # LIST_MODULES_32BIT
        raise c.WinError(c.get_last_error())
    out = []
    for module in handles[:needed.value // c.sizeof(w.HMODULE)]:
        info, name = MODULEINFO(), c.create_unicode_buffer(260)
        if psapi.GetModuleInformation(process, module, c.byref(info), c.sizeof(info)) and psapi.GetModuleBaseNameW(process, module, name, 260):
            out.append((info.lpBaseOfDll or 0, info.SizeOfImage, name.value.lower()))
    return sorted(out)


def locate(table, address):
    for base, size, name in table:
        if base <= address < base + size:
            return name, address - base
    return None, None


def sample(case, samples=300, seconds=10.0, depth=1024):
    case = Path(case)
    owned = json.loads((case / 'owned.private.json').read_text())
    policy = json.loads((case / 'worker-priority.private.json').read_text())
    process = k.OpenProcess(0x0410, False, owned['pid'])
    if not process:
        raise c.WinError(c.get_last_error())
    threads = {}
    try:
        table = modules(process)
        for role in ('render', 'worker'):
            handle = k.OpenThread(0x0002 | 0x0008 | 0x0040, False, policy[role + '_tid'])  # SUSPEND_RESUME|GET_CONTEXT|QUERY
            if not handle or k.GetProcessIdOfThread(handle) != owned['pid']:
                raise ValueError(f'{role} thread does not belong to the owned client.')
            threads[role] = handle
        stats = {role: dict(eip=collections.Counter(), caller=collections.Counter(), stacks=collections.Counter(),
                            chains=collections.Counter(), n=0)
                 for role in threads}
        interval = seconds / samples
        for _ in range(samples):
            for role, handle in threads.items():
                context = WOW64_CONTEXT()
                context.ContextFlags = WOW64_CONTEXT_CONTROL_INTEGER
                if k.Wow64SuspendThread(handle) == 0xFFFFFFFF:
                    continue
                try:
                    if not k.Wow64GetThreadContext(handle, c.byref(context)):
                        continue
                    stack, done = (c.c_ubyte * depth)(), c.c_size_t()
                    k.ReadProcessMemory(process, context.Esp, stack, depth, c.byref(done))
                finally:
                    k.ResumeThread(handle)
                s = stats[role]
                s['n'] += 1
                module, rva = locate(table, context.Eip)
                s['eip'][module or '?'] += 1
                frames, chain = [], [f'{module or "?"}+{(rva or 0):#x}']
                for offset in range(0, done.value - 3, 4):
                    value = struct.unpack_from('<I', bytes(stack), offset)[0]
                    name, rel = locate(table, value)
                    if not name:
                        continue
                    if len(chain) < 6:
                        chain.append(name if name in SYSTEM else f'{name}+{rel:#x}')
                    if name not in SYSTEM and len(frames) < 3:
                        frames.append(f'{name}+{rel:#x}')
                    if len(frames) == 3 and len(chain) >= 6:
                        break
                s['chains'][' < '.join(chain)] += 1
                if frames:
                    s['caller'][frames[0]] += 1
                    s['stacks'][' < '.join(frames)] += 1
            time.sleep(interval)
        return {role: dict(samples=s['n'], instruction_module=s['eip'].most_common(8),
                           first_frame=s['caller'].most_common(12), stacks=s['stacks'].most_common(8),
                           chains=s['chains'].most_common(10))
                for role, s in stats.items()}
    finally:
        for handle in threads.values():
            k.CloseHandle(handle)
        k.CloseHandle(process)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('case')
    parser.add_argument('--samples', type=int, default=300)
    parser.add_argument('--seconds', type=float, default=10.0)
    a = parser.parse_args()
    print(json.dumps(sample(a.case, a.samples, a.seconds), indent=1))
