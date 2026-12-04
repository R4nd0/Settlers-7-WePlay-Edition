"""Read the match observer's output from the owned Gold lab process memory.

The retail game gives its Lua neither G.Game.WriteToFile output nor the io
library. match_sink.lua therefore keeps each output block as a Lua string
`KFTEL|<origin>|<sequence>|<length>|<stream>` + newline + text in a ring of
recent blocks. This module scans the process's private read-write memory for
those strings.
"""
import ctypes as C
from ctypes import wintypes as W
import re

MARKER = re.compile(rb'KFTEL\|([0-9A-Fa-f]{1,16})\|(\d{1,9})\|(\d{1,7})\|')
MEM_COMMIT, MEM_PRIVATE, PAGE_READWRITE = 0x1000, 0x20000, 0x04
CHUNK = 16 * 1024 * 1024
OVERLAP = 1024 * 1024
GAME_ADDRESS_LIMIT = 0xFFFF0000


class MemoryInfo(C.Structure):
    _fields_ = [('base', C.c_void_p), ('allocation_base', C.c_void_p), ('allocation_protect', W.DWORD),
                ('partition', W.WORD), ('size', C.c_size_t), ('state', W.DWORD),
                ('protect', W.DWORD), ('type', W.DWORD)]


_kernel = C.WinDLL('kernel32', use_last_error=True)
_kernel.VirtualQueryEx.argtypes = [W.HANDLE, C.c_void_p, C.POINTER(MemoryInfo), C.c_size_t]
_kernel.VirtualQueryEx.restype = C.c_size_t
_kernel.ReadProcessMemory.argtypes = [W.HANDLE, C.c_void_p, C.c_void_p, C.c_size_t, C.POINTER(C.c_size_t)]
_kernel.ReadProcessMemory.restype = W.BOOL


def regions(process, limit=GAME_ADDRESS_LIMIT):
    """Yield (base, size) of committed private read-write regions below limit."""
    address = 0
    info = MemoryInfo()
    while address < limit and _kernel.VirtualQueryEx(process, address, C.byref(info), C.sizeof(info)):
        base, size = info.base or 0, info.size
        if info.state == MEM_COMMIT and info.type == MEM_PRIVATE and info.protect == PAGE_READWRITE:
            yield base, size
        if size == 0:
            break
        address = base + size


def read(process, address, size):
    buffer, done = C.create_string_buffer(size), C.c_size_t()
    _kernel.ReadProcessMemory(process, address, buffer, size, C.byref(done))
    return buffer.raw[:done.value]


def scan(process, limit=GAME_ADDRESS_LIMIT):
    """Return {(origin, sequence): (stream, text)} for every complete block in memory."""
    blocks = {}
    for base, size in regions(process, limit):
        offset = 0
        while offset < size:
            # Overlap chunks so a block that crosses a boundary is still read whole.
            data = read(process, base + offset, min(CHUNK + OVERLAP, size - offset))
            for match in MARKER.finditer(data):
                origin, sequence, count = match.group(1).decode(), int(match.group(2)), int(match.group(3))
                start = match.end()
                body = data[start:start + count]
                # Lua keeps a NUL after every string; a block never contains one.
                if (len(body) == count and b'\0' not in body
                        and data[start + count:start + count + 1] in (b'\0', b'')):
                    stream, _, text = body.decode('utf-8', 'replace').partition('\n')
                    blocks.setdefault((origin, sequence), (stream, text))
            offset += CHUNK
    return blocks


class Channel:
    """Collect blocks across scans and append each stream to its own file.

    Blocks of one origin are written in sequence order. A missing block is
    awaited until 64 later ones have arrived, or skipped by the final flush.
    """

    def __init__(self, outputs):
        self.outputs = outputs        # stream name -> Path
        self.pending = {}             # (origin, sequence) -> (stream, text)
        self.next = {}                # origin -> next sequence to write
        self.missing = 0

    def collect(self, process):
        for (origin, sequence), block in scan(process).items():
            if sequence >= self.next.get(origin, 1):
                self.pending.setdefault((origin, sequence), block)
        return self.flush()

    def flush(self, final=False):
        written = []
        for origin in sorted({origin for origin, _ in self.pending}):
            while True:
                waiting = sorted(sequence for key, sequence in self.pending if key == origin)
                if not waiting:
                    break
                first, expected = waiting[0], self.next.get(origin, 1)
                if first != expected and not final and first - expected < 64:
                    break
                self.missing += first - expected
                stream, text = self.pending.pop((origin, first))
                self.next[origin] = first + 1
                path = self.outputs.get(stream)
                if path:
                    with path.open('a', encoding='utf-8', newline='\n') as target:
                        target.write(text)
                    written.append(stream)
        return written
