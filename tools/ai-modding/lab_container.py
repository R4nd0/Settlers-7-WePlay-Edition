"""Manage WePlay's own network-denied AppContainer for the Gold bot lab.

The Gold bot adapter only starts inside the AppContainer pinned at build time
and confirms there that loopback and network access are denied. This tool
creates that container for the current Windows user, writes the private pin
for a GoldBotLab build directory, and grants the container access to lab
folders under work/. The container has one custom capability and no network
capability. Remove it with `remove` when the lab is no longer needed.

    python tools/ai-modding/lab_container.py create work/gold-bot-build
    python tools/ai-modding/lab_container.py grant work/my-gold-copy work/kingfredo-matches
    python tools/ai-modding/lab_container.py remove work/my-gold-copy work/kingfredo-matches
"""
import argparse
import ctypes as C
from ctypes import wintypes as W
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[2]
NAME = 'WePlay.GoldBotLab'
DISPLAY = 'WePlay Gold bot lab'
CAPABILITY = 'weplayGoldBotLab'
PIN = 'gold-bot-container.private.h'
ALREADY_EXISTS = -2147024713  # HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)
NETWORK_CAPABILITIES = {'S-1-15-3-1', 'S-1-15-3-2', 'S-1-15-3-3'}

_userenv = C.WinDLL('userenv', use_last_error=True)
_advapi = C.WinDLL('advapi32', use_last_error=True)
_kernel = C.WinDLL('kernel32', use_last_error=True)
_kernelbase = C.WinDLL('kernelbase', use_last_error=True)
_userenv.CreateAppContainerProfile.argtypes = [W.LPCWSTR, W.LPCWSTR, W.LPCWSTR, C.c_void_p, W.DWORD,
                                               C.POINTER(C.c_void_p)]
_userenv.CreateAppContainerProfile.restype = C.c_long
_userenv.DeriveAppContainerSidFromAppContainerName.argtypes = [W.LPCWSTR, C.POINTER(C.c_void_p)]
_userenv.DeriveAppContainerSidFromAppContainerName.restype = C.c_long
_userenv.DeleteAppContainerProfile.argtypes = [W.LPCWSTR]
_userenv.DeleteAppContainerProfile.restype = C.c_long
_advapi.FreeSid.argtypes = [C.c_void_p]
_advapi.ConvertSidToStringSidW.argtypes = [C.c_void_p, C.POINTER(W.LPWSTR)]
_advapi.ConvertStringSidToSidW.argtypes = [W.LPCWSTR, C.POINTER(C.c_void_p)]
_kernel.LocalFree.argtypes = [C.c_void_p]
_kernel.LocalFree.restype = C.c_void_p
_kernelbase.DeriveCapabilitySidsFromName.argtypes = [
    W.LPCWSTR, C.POINTER(C.POINTER(C.c_void_p)), C.POINTER(W.DWORD),
    C.POINTER(C.POINTER(C.c_void_p)), C.POINTER(W.DWORD)]


def _text(sid):
    text = W.LPWSTR()
    if not _advapi.ConvertSidToStringSidW(sid, C.byref(text)):
        raise C.WinError(C.get_last_error())
    try:
        return text.value
    finally:
        _kernel.LocalFree(text)


def container_sid():
    sid = C.c_void_p()
    result = _userenv.DeriveAppContainerSidFromAppContainerName(NAME, C.byref(sid))
    if result:
        raise OSError(f'Cannot derive the lab AppContainer SID ({result & 0xffffffff:#x}).')
    try:
        return _text(sid)
    finally:
        _advapi.FreeSid(sid)


def capability_sid():
    groups, capabilities = C.POINTER(C.c_void_p)(), C.POINTER(C.c_void_p)()
    group_count, capability_count = W.DWORD(), W.DWORD()
    if not _kernelbase.DeriveCapabilitySidsFromName(
            CAPABILITY, C.byref(groups), C.byref(group_count), C.byref(capabilities), C.byref(capability_count)):
        raise C.WinError(C.get_last_error())
    try:
        if capability_count.value != 1:
            raise OSError('Unexpected capability derivation.')
        return _text(capabilities[0])
    finally:
        for array, count in ((groups, group_count.value), (capabilities, capability_count.value)):
            for index in range(count):
                _kernel.LocalFree(array[index])
            _kernel.LocalFree(C.cast(array, C.c_void_p))


def _work_path(path):
    path = Path(path).resolve()
    work = (ROOT / 'work').resolve()
    if not path.is_relative_to(work) or path == work:
        raise ValueError('Use a lab directory inside repository work/.')
    return path


def _granted_path(path):
    """A lab directory, or a game copy in one of the permitted lab folders."""
    from hidden_lab import LAB_FOLDERS
    path = Path(path).resolve()
    if len(path.parents) > 3 and path.parents[1].name == 'i' and path.parents[2].name in LAB_FOLDERS:
        return path
    return _work_path(path)


def create(build_directory):
    """Create the profile (or reuse it) and write the pin for a GoldBotLab build."""
    directory = _work_path(build_directory)
    sid = C.c_void_p()
    result = _userenv.CreateAppContainerProfile(NAME, DISPLAY, DISPLAY, None, 0, C.byref(sid))
    if result == 0:
        _advapi.FreeSid(sid)
    elif result != ALREADY_EXISTS:
        raise OSError(f'Cannot create the lab AppContainer ({result & 0xffffffff:#x}).')
    container, capability = container_sid(), capability_sid()
    if capability in NETWORK_CAPABILITIES:
        raise RuntimeError('The lab capability must not grant network access.')
    directory.mkdir(parents=True, exist_ok=True)
    (directory / PIN).write_text(
        f'constexpr wchar_t GoldBotContainer[]=L"{container}";\n'
        f'constexpr const wchar_t* GoldBotCapabilities[]={{ L"{capability}" }};\n', encoding='ascii')
    return container, capability


def read_pin(build_directory):
    """Return the container SID and capability SIDs from a build's pin file."""
    text = (Path(build_directory) / PIN).read_text(encoding='ascii')
    container = re.search(r'GoldBotContainer\[\]=L"(S-1-15-2-[0-9-]+)"', text)
    capabilities = re.findall(r'L"(S-1-15-3-[0-9-]+)"', text)
    if not container or not capabilities or set(capabilities) & NETWORK_CAPABILITIES:
        raise ValueError('The build directory has no usable lab AppContainer pin.')
    return container.group(1), capabilities


def _icacls(path, *arguments):
    result = subprocess.run(['icacls', str(path), *arguments], capture_output=True, text=True,
                            creationflags=0x08000000)
    if result.returncode:
        raise RuntimeError(f'icacls failed for {path}: {result.stdout.strip()} {result.stderr.strip()}')


def grant(paths):
    """Let the container read, run and write inside the given lab folders."""
    container = container_sid()
    for path in map(_granted_path, paths):
        path.mkdir(parents=True, exist_ok=True)
        _icacls(path, '/grant', f'*{container}:(OI)(CI)M', '/T', '/C', '/Q')


def remove(paths):
    """Revoke folder access and delete the container profile."""
    container = container_sid()
    for path in map(_granted_path, paths):
        if path.exists():
            _icacls(path, '/remove:g', f'*{container}', '/T', '/C', '/Q')
    result = _userenv.DeleteAppContainerProfile(NAME)
    if result:
        raise OSError(f'Cannot delete the lab AppContainer ({result & 0xffffffff:#x}).')


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    commands.add_parser('create', help='Create the container and write a build pin').add_argument(
        'build_directory', type=Path)
    for name, text in (('grant', 'Grant folder access'), ('remove', 'Revoke access and delete the container')):
        commands.add_parser(name, help=text).add_argument('paths', nargs='*', type=Path)
    commands.add_parser('show', help='Print the container and capability SIDs')
    args = parser.parse_args()
    if args.command == 'create':
        container, capability = create(args.build_directory)
        print(f'{NAME}: {container}\ncapability: {capability}')
    elif args.command == 'grant':
        grant(args.paths)
    elif args.command == 'remove':
        remove(args.paths)
    else:
        print(f'{NAME}: {container_sid()}\ncapability: {capability_sid()}')


if __name__ == '__main__':
    main()
