"""Write the current AppContainer pin for a private GoldBotLab build directory.

Run it from the controller that will launch the bot lab. The pin file is private
and stays in the given directory under work/; build_gold.ps1 -GoldBotLab reads it.
"""
import ctypes as C
from ctypes import wintypes as W
from pathlib import Path
import sys

kernel = C.WinDLL('kernel32', use_last_error=True)
security = C.WinDLL('advapi32', use_last_error=True)
kernel.GetCurrentProcess.restype = W.HANDLE
kernel.LocalFree.argtypes = [W.HLOCAL]
kernel.CloseHandle.argtypes = [W.HANDLE]
security.OpenProcessToken.argtypes = [W.HANDLE, W.DWORD, C.POINTER(W.HANDLE)]
security.GetTokenInformation.argtypes = [W.HANDLE, C.c_int, W.LPVOID, W.DWORD, C.POINTER(W.DWORD)]
security.ConvertSidToStringSidW.argtypes = [W.LPVOID, C.POINTER(W.LPWSTR)]


class Entry(C.Structure):
    _fields_ = [('sid', W.LPVOID), ('attributes', W.DWORD)]


class Groups(C.Structure):
    _fields_ = [('count', W.DWORD), ('entries', Entry * 1)]


def field(token, kind):
    size = W.DWORD()
    security.GetTokenInformation(token, kind, None, 0, C.byref(size))
    if not 0 < size.value <= 16384:
        raise C.WinError(C.get_last_error())
    raw = C.create_string_buffer(size.value)
    if not security.GetTokenInformation(token, kind, raw, len(raw), C.byref(size)):
        raise C.WinError(C.get_last_error())
    return raw


def sid(pointer):
    text = W.LPWSTR()
    if not security.ConvertSidToStringSidW(pointer, C.byref(text)):
        raise C.WinError(C.get_last_error())
    try:
        return text.value
    finally:
        kernel.LocalFree(C.cast(text, W.HLOCAL))


def main():
    directory = Path(sys.argv[1]).resolve()
    work = (Path(__file__).resolve().parents[2] / 'work').resolve()
    if not directory.is_relative_to(work) or directory == work:
        raise ValueError('Use a private build directory inside repository work/.')
    token = W.HANDLE()
    if not security.OpenProcessToken(kernel.GetCurrentProcess(), 8, C.byref(token)):
        raise C.WinError(C.get_last_error())
    try:
        if W.DWORD.from_buffer(field(token, 29)).value != 1:
            raise RuntimeError('The controller is not in an AppContainer.')
        raw = field(token, 31)
        identity = sid(W.LPVOID.from_buffer(raw))
        raw = field(token, 30)
        count = W.DWORD.from_buffer(raw).value
        entries = (Entry * count).from_buffer(raw, Groups.entries.offset)
        caps = [sid(entry.sid) for entry in entries]
        if not caps or set(caps) & {'S-1-15-3-1', 'S-1-15-3-2', 'S-1-15-3-3'}:
            raise RuntimeError('Unexpected capability set.')
    finally:
        kernel.CloseHandle(token)
    values = ', '.join(f'L"{value}"' for value in caps)
    directory.mkdir(exist_ok=True)
    (directory / 'gold-bot-container.private.h').write_text(
        f'constexpr wchar_t GoldBotContainer[]=L"{identity}";\n'
        f'constexpr const wchar_t* GoldBotCapabilities[]={{ {values} }};\n', encoding='ascii')


if __name__ == '__main__':
    main()
