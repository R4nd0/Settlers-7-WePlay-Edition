"""What the render thread of an owned test game runs or waits for in the first seconds of a world, under any renderer.

A background thread reads the game's window thread every few milliseconds (suspend, context, top of the stack, resume, as
thread_sampler.py) and, less often, which other threads run at that moment. Every sample has a time, so the first
seconds can be compared with later ones. A wait shows as the system call in the instruction pointer and the game's or
runtime's frames after it. Return addresses are found by scanning: single frames can be left over from earlier calls.
"""
import bisect
import collections
import ctypes as c
from ctypes import wintypes as w
import os
from pathlib import Path
import struct
import threading
import time

from . import thread_sampler as t

k = t.k
user = c.WinDLL('user32')
k.CreateToolhelp32Snapshot.argtypes, k.CreateToolhelp32Snapshot.restype = [w.DWORD, w.DWORD], w.HANDLE


class THREADENTRY32(c.Structure):
    _fields_ = [('dwSize', w.DWORD), ('cntUsage', w.DWORD), ('tid', w.DWORD), ('pid', w.DWORD), ('base', w.LONG), ('delta', w.LONG), ('flags', w.DWORD)]


k.Thread32First.argtypes = k.Thread32Next.argtypes = [w.HANDLE, c.POINTER(THREADENTRY32)]


def exports(path):
    """Sorted (rva, name) of a 32-bit system library, to name the system call a thread waits in."""
    raw = Path(path).read_bytes()
    pe = struct.unpack_from('<I', raw, 60)[0]
    if raw[pe:pe + 4] != b'PE\0\0' or struct.unpack_from('<H', raw, pe + 24)[0] != 0x10B:
        raise ValueError('Not a 32-bit library.')
    count, optional = struct.unpack_from('<H', raw, pe + 6)[0], struct.unpack_from('<H', raw, pe + 20)[0]
    sections = [struct.unpack_from('<4I', raw, pe + 24 + optional + 40 * n + 8) for n in range(count)]

    def at(rva):
        for size, start, stored, offset in sections:
            if start <= rva < start + max(size, stored):
                return rva - start + offset
        raise ValueError('Address outside of the library.')
    table = at(struct.unpack_from('<I', raw, pe + 24 + 96)[0])
    names, functions, name_at, ordinal_at = struct.unpack_from('<I', raw, table + 24)[0], *struct.unpack_from('<3I', raw, table + 28)
    found = []
    for n in range(names):
        text = at(struct.unpack_from('<I', raw, at(name_at) + 4 * n)[0])
        ordinal = struct.unpack_from('<H', raw, at(ordinal_at) + 2 * n)[0]
        found.append((struct.unpack_from('<I', raw, at(functions) + 4 * ordinal)[0], raw[text:raw.index(b'\0', text)].decode('ascii')))
    return sorted(found)


def named(table, rva):
    """The last export at or before the address, the native name where two share it."""
    last = bisect.bisect_right(table, (rva, '\x7f')) - 1
    best = [name for start, name in table[max(0, last - 3):last + 1] if start == table[last][0]]
    return next((name for name in best if name.startswith('Nt')), best[-1] if best else '?')


def threads_of(pid):
    snapshot, entry, found = k.CreateToolhelp32Snapshot(4, 0), THREADENTRY32(dwSize=c.sizeof(THREADENTRY32)), []
    try:
        more = k.Thread32First(snapshot, c.byref(entry))
        while more:
            if entry.pid == pid:
                found.append(entry.tid)
            more = k.Thread32Next(snapshot, c.byref(entry))
    finally:
        k.CloseHandle(snapshot)
    return found


class Sampler(threading.Thread):
    def __init__(self, pid, main, interval=0.004, others_every=8, depth=2048):
        super().__init__(daemon=True)
        self.pid, self.main, self.interval, self.others_every, self.depth = pid, main, interval, others_every, depth
        self.done, self.rows, self.error = threading.Event(), [], None

    def _read(self, handle, depth):
        """(eip, stack bytes) of one thread. Nothing but reads happens while it is held."""
        context, stack, size = t.WOW64_CONTEXT(ContextFlags=t.WOW64_CONTEXT_CONTROL_INTEGER), (c.c_ubyte * depth)(), c.c_size_t()
        if k.Wow64SuspendThread(handle) == 0xFFFFFFFF:
            return None
        try:
            if not k.Wow64GetThreadContext(handle, c.byref(context)):
                return None
            k.ReadProcessMemory(self.process, context.Esp, stack, depth, c.byref(size))
        finally:
            k.ResumeThread(handle)
        return context.Eip, bytes(stack[:size.value])

    def _chain(self, eip, stack, most):
        module, rva = t.locate(self.table, eip)
        chain = [f'{module}!{named(self.names[module], rva)}' if module in self.names else f'{module or "?"}+{(rva or 0):#x}']
        for (value,) in struct.iter_unpack('<I', stack[:len(stack) // 4 * 4]):
            name, rel = t.locate(self.table, value)
            if name and name not in t.SYSTEM:
                chain.append(f'{name}+{rel:#x}')
                if len(chain) > most:
                    break
        return chain

    def run(self):
        handles = {}
        try:
            self.process = k.OpenProcess(0x0410, False, self.pid)
            if not self.process:
                raise c.WinError(c.get_last_error())
            folder = Path(os.environ['SystemRoot']) / 'SysWOW64'
            self.names = {name: exports(folder / name) for name in ('ntdll.dll', 'win32u.dll')}
            self.table, refreshed, n = t.modules(self.process), time.monotonic(), 0
            while not self.done.is_set():
                time.sleep(self.interval)  # finer than waiting for the event
                now, others = time.monotonic(), []
                if now - refreshed > 2 or not handles:
                    self.table, refreshed = t.modules(self.process), now
                    alive = set(threads_of(self.pid))
                    for tid in [x for x in handles if x not in alive]:
                        k.CloseHandle(handles.pop(tid))
                    for tid in alive - set(handles):
                        handle = k.OpenThread(0x0002 | 0x0008 | 0x0040, False, tid)
                        if handle and k.GetProcessIdOfThread(handle) == self.pid:
                            handles[tid] = handle
                        elif handle:
                            k.CloseHandle(handle)
                if self.main not in handles:
                    raise ValueError('The window thread does not belong to the game.')
                found = self._read(handles[self.main], self.depth)
                if n % self.others_every == 0:
                    for tid, handle in handles.items():
                        other = self._read(handle, 1024) if tid != self.main else None
                        if other:
                            chain = self._chain(*other, 4)
                            if not chain[0].startswith(('ntdll.dll!Nt', 'win32u.dll!Nt', 'ntdll.dll!Zw')):
                                others.append((tid, chain))
                if found:
                    self.rows.append((now, self._chain(*found, 10), others if n % self.others_every == 0 else None))
                n += 1
        except Exception as error:  # noqa: BLE001 - reported by the caller, the game runs on
            self.error = f'{type(error).__name__}: {error}'
        finally:
            for handle in handles.values():
                k.CloseHandle(handle)

    def stop(self):
        self.done.set()
        self.join(10)
        return self.rows


def summary(rows, begin, end, most=14):
    """Shares of the samples between two times: what runs, what waits, by module and by chain."""
    part = [row for row in rows if begin <= row[0] < end]
    waits = [row for row in part if '!Nt' in row[1][0] or '!Zw' in row[1][0]]
    count = lambda values, least=most: [[round(100 * n / max(1, len(part)), 1), value] for value, n in collections.Counter(values).most_common(least)]  # noqa: E731
    looked = [row for row in part if row[2] is not None]
    return dict(samples=len(part), waiting=round(100 * len(waits) / max(1, len(part)), 1), calls=count(row[1][0] for row in waits),
                running=count(row[1][0].split('+')[0].split('!')[0] for row in part if row not in waits),
                waits=count(' < '.join(row[1][:8]) for row in waits), first_frames=count(row[1][1] if len(row[1]) > 1 else '-' for row in part),
                others_running=round(sum(len(row[2]) for row in looked) / max(1, len(looked)), 2),
                others=[[n, value] for value, n in collections.Counter(' < '.join(chain[:4]) for row in looked for _, chain in row[2]).most_common(most)])
