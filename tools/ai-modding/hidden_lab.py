"""Where the bot lab may run without disturbing the person at the PC.

Game copies belong into one of the lab folders whose program paths Windows
already allows (no firewall question), and the game runs on a desktop that is
never shown. The bot game lives in an AppContainer, so its desktop has to admit
that container; an ordinary new desktop would refuse it.
"""
import ctypes
from ctypes import wintypes
import importlib.util
import msvcrt
import os
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
DESKTOP = 'WePlayBotLab'
LAB_FOLDERS = ('gold-pair', 'remaster-room', 'local-pair-24')


def _plain(path):
    from tools.graphics_lab import game
    return game.graphics_profile._plain(path)


def game_copy(path):
    """A game copy: below repository work/ or <lab folder>/i/<seat>/<copy>."""
    path = _plain(path)
    if path.is_relative_to(ROOT / 'work') and path != ROOT / 'work':
        return path
    if len(path.parents) > 3 and path.parents[1].name == 'i' and path.parents[2].name in LAB_FOLDERS:
        return path
    raise ValueError('Use a game copy below work/ or below i/ of a permitted lab folder.')


def require_no_firewall_question(path):
    """Stop before the start when Windows has no complete rule for this copy."""
    path = _plain(path)
    if path.parents[2].name not in LAB_FOLDERS:
        raise ValueError('Hidden matches need a copy below i/ of a permitted lab folder.')
    script = path.parents[2].parent / 'gold-pair/firewall_known.py'
    spec = importlib.util.spec_from_file_location('firewall_known', script)
    known = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(known)
    asks = known.asks(path, known.rules(), True)
    if asks:
        raise RuntimeError(f'Windows would ask a firewall question for {asks}.')


def run_hidden(log, command, container):
    """Run the command on a desktop of its own, opened for this container; return its exit code.

    One match at a time: as soon as a second game started, both stopped computing
    turns, on one shared desktop and on two separate ones (seen 2026-12-28, cause open)."""
    lock = (ROOT / 'work/bot-lab-hidden.lock').open('a+b')
    lock.seek(0)
    try:
        msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
    except OSError:
        lock.close()
        raise RuntimeError('Another hidden match is running; two at once stop each other.') from None
    name = f'{DESKTOP}{os.getpid()}'
    from tools.graphics_lab import hidden_desktop
    advapi = ctypes.WinDLL('advapi32', use_last_error=True)
    kernel = ctypes.WinDLL('kernel32', use_last_error=True)
    user = ctypes.WinDLL('user32', use_last_error=True)

    class Attributes(ctypes.Structure):
        _fields_ = [('length', wintypes.DWORD), ('descriptor', ctypes.c_void_p), ('inherit', wintypes.BOOL)]

    advapi.ConvertStringSecurityDescriptorToSecurityDescriptorW.argtypes = [
        wintypes.LPCWSTR, wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p), ctypes.c_void_p]
    kernel.LocalFree.argtypes = [ctypes.c_void_p]
    user.CreateDesktopW.restype = wintypes.HANDLE
    user.CreateDesktopW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD,
                                    wintypes.DWORD, ctypes.c_void_p]
    user.CloseDesktop.argtypes = [wintypes.HANDLE]
    # Interactive user, system and this one container; low label because container processes run low.
    text = f'D:(A;;GA;;;IU)(A;;GA;;;SY)(A;;GA;;;{container})S:(ML;;NW;;;LW)'
    descriptor = ctypes.c_void_p()
    if not advapi.ConvertStringSecurityDescriptorToSecurityDescriptorW(text, 1, ctypes.byref(descriptor), None):
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        attributes = Attributes(ctypes.sizeof(Attributes), descriptor, False)
        desktop = user.CreateDesktopW(name, None, None, 0, 0x10000000, ctypes.byref(attributes))
        if not desktop:
            raise ctypes.WinError(ctypes.get_last_error())
    finally:
        kernel.LocalFree(descriptor)
    try:
        hidden_desktop.NAME = name
        return hidden_desktop.run(str(log), [sys.executable, '-u', *map(str, command)])
    finally:
        user.CloseDesktop(desktop)
        lock.close()
