"""Run a lab command on a separate Windows desktop of this session that is never shown.

    python hidden_desktop.py <log> <program> [arguments]

The program and all its children live on that desktop: no window appears, the
mouse and the keyboard stay with the person at the PC. Observed 2026-12-27 with
the Ubisoft and the Gold copy: with DXVK the game starts, opens a world, computes
turns, answers the Lua bridge and ends with 0. D3D9On12 cannot create its device
there (D3DERR_INVALIDCALL), and mouse or key input does not reach it. Windows
Graphics Capture refuses the window; `picture` below works.
"""
import ctypes
import msvcrt
import os
import subprocess
import sys
from ctypes import wintypes

NAME = 'WePlayLab'


class StartupInfo(ctypes.Structure):
    _fields_ = [('cb', wintypes.DWORD), ('reserved', wintypes.LPWSTR), ('desktop', wintypes.LPWSTR), ('title', wintypes.LPWSTR),
                *((name, wintypes.DWORD) for name in ('x', 'y', 'width', 'height', 'columns', 'rows', 'fill', 'flags')),
                ('show', wintypes.WORD), ('reserved_size', wintypes.WORD), ('reserved_data', ctypes.c_void_p),
                ('input', wintypes.HANDLE), ('output', wintypes.HANDLE), ('error', wintypes.HANDLE)]


class ProcessInformation(ctypes.Structure):
    _fields_ = [('process', wintypes.HANDLE), ('thread', wintypes.HANDLE), ('pid', wintypes.DWORD), ('tid', wintypes.DWORD)]


def run(log, command):
    """Start the command there, wait for it and return its exit code. Output goes to the log."""
    user32, kernel32 = ctypes.WinDLL('user32', use_last_error=True), ctypes.WinDLL('kernel32', use_last_error=True)
    user32.CreateDesktopW.restype = wintypes.HANDLE
    user32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
    desktop = user32.CreateDesktopW(NAME, None, None, 0, 0x10000000, None)
    if not desktop:
        raise ctypes.WinError(ctypes.get_last_error())
    with open(log, 'ab', 0) as output, open('nul', 'rb') as nothing:
        handles = [msvcrt.get_osfhandle(item.fileno()) for item in (nothing, output)]
        for handle in handles:
            os.set_handle_inheritable(handle, True)
        info, process = StartupInfo(), ProcessInformation()
        info.cb, info.desktop, info.flags = ctypes.sizeof(info), 'WinSta0\\' + NAME, 0x100
        info.input, info.output, info.error = handles[0], handles[1], handles[1]
        line = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
        if not kernel32.CreateProcessW(None, line, None, None, True, 0x08000000, None, None, ctypes.byref(info), ctypes.byref(process)):
            raise ctypes.WinError(ctypes.get_last_error())
        kernel32.WaitForSingleObject(process.process, 0xffffffff)
        code = wintypes.DWORD()
        kernel32.GetExitCodeProcess(process.process, ctypes.byref(code))
        for handle in (process.thread, process.process):
            kernel32.CloseHandle(handle)
    return code.value


def picture(window, path):
    """Save what the game window shows. Call it from a program on the same desktop."""
    from PIL import Image
    user32, gdi32 = ctypes.WinDLL('user32'), ctypes.WinDLL('gdi32')
    for function in (gdi32.CreateCompatibleDC, gdi32.CreateCompatibleBitmap, gdi32.SelectObject, user32.GetDC):
        function.restype = ctypes.c_void_p
    handle, area = wintypes.HWND(window), wintypes.RECT()
    user32.GetClientRect(handle, ctypes.byref(area))
    width, height = area.right, area.bottom
    source = ctypes.c_void_p(user32.GetDC(handle))
    memory = ctypes.c_void_p(gdi32.CreateCompatibleDC(source))
    bitmap = ctypes.c_void_p(gdi32.CreateCompatibleBitmap(source, width, height))
    before = ctypes.c_void_p(gdi32.SelectObject(memory, bitmap))
    try:
        if not user32.PrintWindow(handle, memory, 3):  # client area, with the contents the graphics card drew
            raise OSError('PrintWindow failed')
        header = (ctypes.c_uint32 * 10)(40, width, 0x100000000 - height, 1 | 32 << 16)
        data = (ctypes.c_ubyte * (width * height * 4))()
        gdi32.GetDIBits(memory, bitmap, 0, height, data, header, 0)
        Image.frombuffer('RGB', (width, height), bytes(data), 'raw', 'BGRX', 0, 1).save(path)
    finally:
        gdi32.SelectObject(memory, before)
        gdi32.DeleteObject(bitmap)
        gdi32.DeleteDC(memory)
        user32.ReleaseDC(handle, source)


if __name__ == '__main__':
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    raise SystemExit(run(sys.argv[1], sys.argv[2:]))
