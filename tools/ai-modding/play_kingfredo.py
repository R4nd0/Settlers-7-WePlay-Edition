"""Play Kingfredo in an isolated Windows test copy and restore its archives."""

import argparse
import json
from pathlib import Path
import sys

from build_kingfredo import ROOT, sha

sys.path.insert(0, str(ROOT))
from tools.graphics_lab import game

NAMES = ('Shr.bba', 'Interface.bba')


def files(folder):
    return {name: game.recovery.plain(folder / name) for name in NAMES}


def _image_path(pid):
    """Full executable path of a process, or None when it cannot be queried."""
    import ctypes as C
    from ctypes import wintypes as W
    kernel = C.WinDLL('kernel32', use_last_error=True)
    kernel.OpenProcess.restype = W.HANDLE
    handle = kernel.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not handle:
        return None
    try:
        size = W.DWORD(32768)
        buffer = C.create_unicode_buffer(size.value)
        if not kernel.QueryFullProcessImageNameW(handle, 0, buffer, C.byref(size)):
            return None
        return Path(buffer.value)
    finally:
        kernel.CloseHandle(handle)


def require_closed(copy=None):
    """Refuse while an S7 client runs; with copy, only clients started from that game copy count.

    Parallel lab matches each use their own game copy, so a match may restore its
    copy while another copy's client still runs. A client whose path cannot be
    read counts as running from the copy.
    """
    for process in game.isolated_process.Windows().processes():
        if process.exe.casefold() not in ('settlers7r.exe', 'settlers7.exe'):
            continue
        if copy is None:
            raise RuntimeError('Close all S7 clients before switching AI archives.')
        path = _image_path(process.pid)
        if path is None or game.recovery.plain(path).is_relative_to(game.recovery.plain(copy)):
            raise RuntimeError('Close the S7 client of this game copy before switching AI archives.')


def read_checked(paths, digests):
    content = {name: path.read_bytes() for name, path in paths.items()}
    if {name: sha(data) for name, data in content.items()} != digests:
        raise ValueError('The archive pair does not match the Kingfredo build receipt.')
    return content


def wait_closed(copy=None, seconds=30):
    """Wait until no S7 client of the copy runs; a terminated game can take a moment to exit."""
    import time
    deadline = time.monotonic() + seconds
    while True:
        try:
            return require_closed(copy)
        except RuntimeError:
            if time.monotonic() > deadline:
                raise
            time.sleep(1)


def restore(targets, backups, receipt, staging, copy=None):
    # Match 76 failed to restore: the terminated game was still exiting.
    wait_closed(copy)
    original = read_checked(backups, receipt['input_sha256'])
    for name, target in targets.items():
        if game.digest(target) not in (receipt['input_sha256'][name], receipt['output_sha256'][name]):
            raise RuntimeError(f'{name} was changed externally. Keep the backup for manual recovery.')
    for name, target in targets.items():
        if game.digest(target) != receipt['input_sha256'][name]:
            game.graphics_profile.atomic_write(target, original[name], staging)
    read_checked(targets, receipt['input_sha256'])


def play(root, package, case, recover):
    root = game.lab_path(root)
    case = game.lab_path(case)
    if root == case or case.is_relative_to(root) or root.is_relative_to(case):
        raise ValueError('Choose separate game and case directories under work/.')
    package = game.recovery.plain(package)
    edition, _, _ = game.platform.load(root)
    archives = root / ('Data/Base/BBA' if edition['edition'] == 'gold' else 'Base/BBA')
    targets = files(archives)
    archive_case = case.with_name(case.name + '-archives')
    backups = files(archive_case)
    journal = archive_case / 'build.json'

    with game.graphics_profile.session_lock(root):
        require_closed()
        if recover:
            receipt = json.loads(journal.read_text(encoding='utf-8'))
            restore(targets, backups, receipt, archive_case)
            print('Original archive pair restored.')
            return
        if case.exists() or archive_case.exists():
            raise ValueError('Choose a fresh case directory.')
        receipt = json.loads((package / 'build.json').read_text(encoding='utf-8'))
        if receipt.get('profile') != 'Kingfredo':
            raise ValueError('Select a Kingfredo build directory.')
        original = read_checked(targets, receipt['input_sha256'])
        modified = read_checked(files(package), receipt['output_sha256'])
        archive_case.mkdir(parents=True)
        for name, backup in backups.items():
            game.graphics_profile.atomic_write(backup, original[name], archive_case)
        game.graphics_profile.atomic_write(
            journal, (json.dumps(receipt, indent=2) + '\n').encode('utf-8'), archive_case)
        try:
            for name, target in targets.items():
                game.graphics_profile.atomic_write(target, modified[name], archive_case)
            read_checked(targets, receipt['output_sha256'])
            report = game.run(root, case, width=1280, height=720, output_width=1280, output_height=720)
            if report['exit_code'] != 0:
                raise RuntimeError(f'Test game exited with code {report["exit_code"]}.')
        finally:
            restore(targets, backups, receipt, archive_case)
            print('Original archive pair restored.', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('game_copy', type=Path)
    parser.add_argument('built_archives', type=Path)
    parser.add_argument('case_directory', type=Path)
    parser.add_argument('--recover', action='store_true')
    args = parser.parse_args()
    try:
        play(args.game_copy, args.built_archives, args.case_directory, args.recover)
    except (OSError, ValueError, RuntimeError) as error:
        parser.exit(1, f'{error}\n')


if __name__ == '__main__':
    main()
