"""Lab: ask the scheduled task (setup.ps1) to run the pinned WFP helper for one test copy, instead of a Windows prompt.

`start` has the shape of tools/installer/network_elevation.start and returns the same kind of process object.
"""
import ctypes as C
import os
import subprocess
import time
from ctypes import wintypes as W
from pathlib import Path

TASK = 'WePlay Testlabor Netzwerk'
GATE = Path(os.environ.get('ProgramFiles', 'C:/Program Files')) / 'WePlayLab/weplay_lab_network.exe'
SHELL = Path(os.environ['SystemRoot']) / 'System32/WindowsPowerShell/v1.0/powershell.exe'
RUN = ("$ErrorActionPreference='Stop';$s=New-Object -ComObject Schedule.Service;$s.Connect();"
       "$t=$s.GetFolder('\\').GetTask($env:S7_LAB_TASK);[void]$t.Run([string[]]@($env:S7_LAB_ACTION,$env:S7_LAB_GAME))")


class Entry(C.Structure):
    _fields_ = [('size', W.DWORD), ('usage', W.DWORD), ('pid', W.DWORD), ('heap', C.c_void_p), ('module', W.DWORD),
                ('threads', W.DWORD), ('parent', W.DWORD), ('priority', C.c_long), ('flags', W.DWORD), ('name', C.c_wchar * 260)]


def _kernel():
    k = C.WinDLL('kernel32', use_last_error=True)
    k.CreateToolhelp32Snapshot.restype = k.OpenProcess.restype = W.HANDLE
    for name in ('Process32FirstW', 'Process32NextW'):
        getattr(k, name).argtypes = [W.HANDLE, C.POINTER(Entry)]
    k.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
    k.CloseHandle.argtypes = [W.HANDLE]
    k.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
    k.GetExitCodeProcess.argtypes = [W.HANDLE, C.POINTER(W.DWORD)]
    k.QueryFullProcessImageNameW.argtypes = [W.HANDLE, W.DWORD, W.LPWSTR, C.POINTER(W.DWORD)]
    return k


def _gates(k):
    snapshot = k.CreateToolhelp32Snapshot(2, 0)
    entry, found = Entry(), set()
    entry.size = C.sizeof(entry)
    more = k.Process32FirstW(snapshot, C.byref(entry))
    while more:
        if entry.name.lower() == GATE.name.lower():
            found.add(entry.pid)
        more = k.Process32NextW(snapshot, C.byref(entry))
    k.CloseHandle(snapshot)
    return found


class Process:
    def __init__(self, k, handle):
        self.k, self.handle = k, handle

    def poll(self):
        result = self.k.WaitForSingleObject(self.handle, 0)
        if result == 258:
            return None
        code = W.DWORD()
        if result or not self.k.GetExitCodeProcess(self.handle, C.byref(code)):
            raise C.WinError(C.get_last_error())
        return code.value

    def wait(self, timeout=180):
        end = time.monotonic() + timeout
        while (code := self.poll()) is None:
            if time.monotonic() >= end:
                raise TimeoutError('The lab network helper is still active.')
            self.k.WaitForSingleObject(self.handle, 100)
        return code

    def close(self):
        if self.handle:
            self.k.CloseHandle(self.handle)
            self.handle = None


def available():
    return GATE.is_file()


def start(helper, executable, action):
    """`helper` names the copy's own helper; the task uses its protected copy of the same pinned file."""
    if action not in ('serve-lan', 'install'):
        raise ValueError('lab: this action needs a person')
    k = _kernel()
    before = _gates(k)
    environment = dict(os.environ, S7_LAB_TASK=TASK, S7_LAB_ACTION=action, S7_LAB_GAME=str(Path(executable).resolve()))
    asked = subprocess.run([str(SHELL), '-NoProfile', '-NonInteractive', '-Command', RUN], env=environment,
                           capture_output=True, timeout=30, creationflags=0x08000000)
    if asked.returncode:
        raise RuntimeError('lab: the task did not start: ' + asked.stderr.decode('utf-8', 'replace')[:300])
    end = time.monotonic() + 10
    while time.monotonic() < end:
        for pid in _gates(k) - before:
            handle = k.OpenProcess(0x101000, False, pid)
            if not handle:
                continue  # it opens itself for reading right after its start
            path, size = C.create_unicode_buffer(1024), W.DWORD(1024)
            if k.QueryFullProcessImageNameW(handle, 0, path, C.byref(size)) and os.path.normcase(path.value) == os.path.normcase(str(GATE)):
                return Process(k, handle)
            k.CloseHandle(handle)
        time.sleep(.02)
    raise RuntimeError('lab: the network helper ended at once or did not appear')
