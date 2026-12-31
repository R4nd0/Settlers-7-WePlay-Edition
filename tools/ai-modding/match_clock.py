"""Read the verified Gold client's map state and clock through its owned handle."""
import ctypes as C
from ctypes import wintypes as W
import struct

STOCK_IMAGE_BASE = 0x400000
GETTERS = (
    (0x1AB3A0, 7, '558bec83e4c0a1f0830f01dd4018'),
    (0x1AB100, 10, '558bec83e4c083ec40a1f0830f018b482c49894c24'),
    (0x1AA780, 4, '558beca110830f0183b88401000002751080b8b4010000007507'),
)
POPULATION_GETTERS = (
    (0x4E013B, 2, '8b0d4c830f018a51043c19720433f6eb1b0fb6d20fb6f069d2d40000008b8c0aa000000069f6c4050000033185f6750e'),
    (0x4E0182, None, 'db4648'),
    (0x4E01C7, 2, '8b0d4c830f018a51043c19720433c0eb1b0fb6d20fb6c069d2d40000008b8c0aa000000069c0c40500000301db4044'),
)


class MatchClock:
    def __init__(self, owned):
        owned.owned()
        self.process = owned.child.process
        self.base = owned.image_base
        self.read_process = C.WinDLL('kernel32', use_last_error=True).ReadProcessMemory
        self.read_process.argtypes = [W.HANDLE, W.LPCVOID, W.LPVOID, C.c_size_t, C.POINTER(C.c_size_t)]
        self.read_process.restype = W.BOOL
        self.verify(GETTERS)

    def verify(self, getters):
        for rva, relocation, stock in getters:
            expected = bytearray.fromhex(stock)
            if relocation is not None:
                pointer = struct.unpack_from('<I', expected, relocation)[0]
                struct.pack_into('<I', expected, relocation, pointer + self.base - STOCK_IMAGE_BASE)
            if self.read(self.base + rva, len(expected)) != expected:
                raise ValueError(f'Gold getter signature mismatch at RVA {rva:#x}.')

    def read(self, address, size):
        data = C.create_string_buffer(size)
        count = C.c_size_t()
        if not self.read_process(self.process, address, data, size, C.byref(count)) or count.value != size:
            raise C.WinError(C.get_last_error())
        return data.raw

    def uint(self, address):
        return struct.unpack('<I', self.read(address, 4))[0]

    def in_map(self):
        world = self.uint(self.base + 0xCF8310)
        return world and self.uint(world + 0x184) == 2 and self.read(world + 0x1B4, 1) == b'\0'

    def sample(self):
        if not self.in_map():
            return None
        clock = self.uint(self.base + 0xCF83F0)
        if not clock:
            return None
        duration = struct.unpack('<d', self.read(clock + 0x18, 8))[0]
        return {'turn_duration_ms': duration, 'turn': (self.uint(clock + 0x2C) - 1) & 0xFFFFFFFF}

    def state(self):
        """Raw fields of world and clock: tells a match that stands still from a running one."""
        world, clock = self.uint(self.base + 0xCF8310), self.uint(self.base + 0xCF83F0)
        return {'world_180': self.read(world + 0x180, 0x40).hex(' ', 4) if world else None,
                'clock_00': self.read(clock, 0x80).hex(' ', 4) if clock else None}

    def population(self, player):
        root = self.uint(self.base + 0xCF834C)
        page = self.read(root + 4, 1)[0]
        table = self.uint(self.uint(root + page * 0xD4 + 0xA0))
        limit, used = struct.unpack('<ii', self.read(table + player * 0x5C4 + 0x44, 8))
        if not (0 < limit <= 10000 and 0 <= used <= 10000):
            return None
        return {'population': used, 'population_limit': limit, 'spare': limit - used}
