"""Writes LICENSES.txt: the licence texts of every Rust crate that is part of mapsmith.exe. Run it after a change of Cargo.lock."""
import json
from pathlib import Path
import subprocess

HERE = Path(__file__).resolve().parent


def main():
    names = subprocess.run(['cargo', 'tree', '--offline', '--locked', '-e', 'normal', '--prefix', 'none', '--format', '{p}'], cwd=HERE,
                           capture_output=True, text=True, check=True).stdout
    used = {tuple(line.split()[:2]) for line in names.splitlines() if line and not line.startswith('mapsmith ')}
    metadata = json.loads(subprocess.run(['cargo', 'metadata', '--offline', '--locked', '--format-version', '1', '--filter-platform',
                                          'x86_64-pc-windows-msvc'], cwd=HERE,
                                         capture_output=True, check=True).stdout)
    texts = {}
    for package in sorted(metadata['packages'], key=lambda p: p['name']):
        if (package['name'], 'v' + package['version']) not in used:
            continue
        folder = Path(package['manifest_path']).parent
        files = [path for path in sorted(folder.iterdir()) if path.name.upper().startswith(('LICENSE', 'LICENCE', 'COPYING'))]
        # Where MIT is one of the choices, its text is enough.
        files = [path for path in files if 'MIT' in path.name.upper()] or files
        if not files:
            raise SystemExit(f'no licence text: {package["name"]}')
        text = '\n\n'.join(path.read_text(encoding='utf-8').replace('\r\n', '\n').strip() for path in files)
        texts.setdefault(text, []).append(f'{package["name"]} {package["version"]} ({package["license"]})')
    parts = ['mapsmith.exe contains these Rust crates.\n']
    parts += ['=' * 78 + '\n' + '\n'.join(crates) + '\n\n' + text + '\n' for text, crates in texts.items()]
    (HERE / 'LICENSES.txt').write_text('\n'.join(parts), encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
