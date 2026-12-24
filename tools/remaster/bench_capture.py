"""Python side of bench_capture.cpp: build it once, then record frame bursts."""
import hashlib
import json
import os
import subprocess
from pathlib import Path

import numpy as np

SOURCE = Path(__file__).with_name('bench_capture.cpp')


def build(folder):
    """Path of the capture program for the current source; compiled on first use."""
    raw = SOURCE.read_bytes()
    target = Path(folder).resolve() / ('bench-capture-' + hashlib.sha256(raw).hexdigest()[:12]) / 'bench_capture.exe'
    if target.exists():
        return target
    target.parent.mkdir(parents=True, exist_ok=True)
    finder = Path(os.environ['ProgramFiles(x86)']) / 'Microsoft Visual Studio/Installer/vswhere.exe'
    install = subprocess.run([str(finder), '-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                              '-property', 'installationPath'], capture_output=True, text=True, check=True).stdout.strip()
    if not install:
        raise RuntimeError('Visual Studio C++ Build Tools are required.')
    script = target.parent / 'build.cmd'
    script.write_text(f'@call "{install}\\VC\\Auxiliary\\Build\\vcvarsall.bat" x64 >nul\n'
                      f'@cl /nologo /std:c++20 /EHsc /MT /W3 /O2 "{SOURCE}" /Fo:build.obj /Fe:build.exe '
                      '/link d3d11.lib dwmapi.lib user32.lib windowsapp.lib\n')
    result = subprocess.run(['cmd', '/d', '/c', str(script)], cwd=target.parent, capture_output=True, text=True, errors='replace')
    if result.returncode:
        raise RuntimeError('Capture program did not compile:\n' + result.stdout[-3000:] + result.stderr[-1000:])
    os.replace(target.parent / 'build.exe', target)
    return target


class Burst:
    """Raw frames on disk, mapped read-only: images[n] is HxW (luma) or HxWx4 (BGRA)."""
    def __init__(self, path, answer):
        self.path, self.times = Path(path), answer['times']
        shape = (len(self.times), answer['height'], answer['width']) + (() if answer['channels'] == 1 else (4,))
        self.images = np.memmap(self.path, np.uint8, 'r', shape=shape)

    def discard(self):
        self.images._mmap.close()
        del self.images
        self.path.unlink()


class Capture:
    def __init__(self, program, window):
        self.process = subprocess.Popen([str(program), str(int(window))], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        text=True, encoding='utf-8', creationflags=subprocess.CREATE_NO_WINDOW)
        self.path = None
        self._answer()

    def _answer(self):
        line = self.process.stdout.readline()
        answer = json.loads(line) if line else dict(ok=False, error='capture program ended')
        if not answer['ok']:
            raise RuntimeError('Capture: ' + answer['error'])
        return answer

    def _send(self, text):
        self.process.stdin.write(text + '\n')
        self.process.stdin.flush()
        return self._answer()

    def begin(self, path, frames, luma=False):
        self.path = Path(path).resolve()
        self._send(f'begin {frames} {"luma" if luma else "bgra"} {self.path}')

    def end(self, timeout):
        answer = self._send(f'end {int(timeout * 1000)}')
        if answer['resized'] or not answer['times']:
            raise RuntimeError('Capture: window changed or no frames.')
        return Burst(self.path, answer)

    def record(self, path, frames, luma=False, timeout=15):
        self.begin(path, frames, luma)
        return self.end(timeout)

    def close(self):
        self.process.stdin.close()
        try:
            self.process.wait(10)
        except subprocess.TimeoutExpired:
            self.process.kill()
