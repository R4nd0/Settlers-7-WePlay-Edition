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


def require_closed():
    if any(p.exe.casefold() in ('settlers7r.exe', 'settlers7.exe')
           for p in game.isolated_process.Windows().processes()):
        raise RuntimeError('Close all S7 clients before switching AI archives.')


def read_checked(paths, digests):
    content = {name: path.read_bytes() for name, path in paths.items()}
    if {name: sha(data) for name, data in content.items()} != digests:
        raise ValueError('The archive pair does not match the Kingfredo build receipt.')
    return content


def restore(targets, backups, receipt, staging):
    require_closed()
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
