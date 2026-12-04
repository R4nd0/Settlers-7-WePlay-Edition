"""Finite, file-only probe of the lifetime of the current Windows execution job."""
import argparse
import ctypes as C
from ctypes import wintypes as W
from datetime import datetime
import json
import os
from pathlib import Path
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/installer'))
from isolated_process import JobLimits


def job_flags():
    kernel = C.WinDLL('kernel32', use_last_error=True)
    kernel.GetCurrentProcess.restype = W.HANDLE
    kernel.IsProcessInJob.argtypes = [W.HANDLE, W.HANDLE, C.POINTER(W.BOOL)]
    kernel.QueryInformationJobObject.argtypes = [
        W.HANDLE, C.c_int, W.LPVOID, W.DWORD, C.POINTER(W.DWORD),
    ]
    member = W.BOOL()
    if not kernel.IsProcessInJob(kernel.GetCurrentProcess(), None, C.byref(member)):
        raise C.WinError(C.get_last_error())
    data = JobLimits()
    if member and not kernel.QueryInformationJobObject(None, 9, C.byref(data), C.sizeof(data), None):
        return {'job_member': True, 'query_error': C.get_last_error()}
    flags = data.basic.flags
    return {'job_member': bool(member.value), 'flags': hex(flags),
            'kill_on_close': bool(flags & 0x2000), 'job_time_limit': bool(flags & 4)}


def probe(path, seconds, print_heartbeat):
    started = time.monotonic()
    path.parent.mkdir(parents=True, exist_ok=True)
    def record(event):
        row = {'event': event, 'at': datetime.now().astimezone().isoformat(),
               'seconds': round(time.monotonic() - started, 3)}
        if event == 'start':
            row.update(pid=os.getpid(), parent=os.getppid(), **job_flags())
        data = json.dumps(row)
        with path.open('a', encoding='utf-8') as stream:
            stream.write(data + '\n')
        if event != 'heartbeat' or print_heartbeat:
            print(data, flush=True)
    record('start')
    try:
        while time.monotonic() - started < seconds:
            time.sleep(2)
            record('heartbeat')
    finally:
        record('finally')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('path', type=Path)
    parser.add_argument('seconds', type=int)
    parser.add_argument('--print-heartbeat', action='store_true')
    args = parser.parse_args()
    probe(args.path, args.seconds, args.print_heartbeat)
