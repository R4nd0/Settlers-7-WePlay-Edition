import struct
import tempfile
import threading
import time
import unittest
from pathlib import Path

from tools.graphics_lab import s7_lua_bridge as bridge


class StubTests(unittest.TestCase):
    def test_stub_branches_and_operands(self):
        code_base, data_base = 0x00A00000, 0x00B00000
        stub = bridge.assemble_stub(code_base, data_base, 1104, 1168)
        self.assertEqual(stub[:5], b'\x68' + struct.pack('<I', data_base + 16))
        self.assertEqual(stub[5:11], b'\xff\x15' + struct.pack('<I', bridge.IAT_LOAD_LIBRARY_W))
        # Every JZ rel32 must land on a "mov dword [data],status" failure block.
        targets = []
        for at in range(len(stub) - 6):
            if stub[at:at + 2] == b'\x0f\x84':
                targets.append(at + 6 + struct.unpack_from('<i', stub, at + 2)[0])
        self.assertEqual(len(targets), 2)
        for target, status in zip(targets, (1, 2)):
            self.assertEqual(stub[target:target + 2], b'\xc7\x05')
            self.assertEqual(struct.unpack_from('<II', stub, target + 2), (data_base, status))
            self.assertEqual(stub[target + 10:target + 15], b'\x33\xc0\xc2\x04\x00')
        self.assertIn(b'\xff\x15' + struct.pack('<I', bridge.IAT_GET_PROC_ADDRESS), stub)
        self.assertIn(b'\x68' + struct.pack('<I', data_base + 1168) + b'\xff\xd0', stub)
        self.assertIn(b'\xa3' + struct.pack('<I', data_base + 4), stub)


class ProtocolTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.case = Path(self.directory.name)
        self.client = bridge.Bridge(self.case)

    def tearDown(self):
        self.directory.cleanup()

    def answer(self, status, kind, payload, delay=0.05):
        def worker():
            time.sleep(delay)
            raw = (self.case / 'lua-bridge.private.request').read_bytes()
            magic, version, sequence, length = bridge.REQUEST.unpack_from(raw)
            assert magic == b'S7LB' and version == 1 and len(raw) == 16 + length
            self.seen = raw[16:].decode()
            blob = bridge.RESPONSE.pack(b'S7LR', 1, sequence, status, kind, len(payload)) + payload
            (self.case / f'lua-bridge-{sequence}.private.response').write_bytes(blob)
        thread = threading.Thread(target=worker)
        thread.start()
        return thread

    def test_scalar_values(self):
        for status, kind, payload, expected in ((0, 3, b'hi', 'hi'), (0, 2, struct.pack('<d', 2.5), 2.5),
                                                 (0, 1, b'\1', True), (0, 0, b'', None)):
            thread = self.answer(status, kind, payload)
            self.assertEqual(self.client.eval('x'), expected)
            thread.join()
            self.assertEqual(self.seen, 'return x')

    def test_errors_raise(self):
        thread = self.answer(2, 3, b'boom')
        with self.assertRaises(bridge.LuaError):
            self.client.call('error("boom")')
        thread.join()

    def test_sequence_increases(self):
        thread = self.answer(0, 0, b'')
        first = self.client.run('return nil')['sequence']
        thread.join()
        (self.case / 'lua-bridge-live.private.json').write_text('{"last_sequence": 41}')
        thread = self.answer(0, 0, b'')
        self.assertEqual(self.client.run('return nil')['sequence'], 42)
        thread.join()
        self.assertGreaterEqual(first, 1)

    def test_number_is_never_given_twice(self):
        """The answer is there, the state file still names the number before."""
        (self.case / 'lua-bridge-live.private.json').write_text('{"last_sequence": 7}')
        numbers = []
        for _ in range(3):
            thread = self.answer(0, 0, b'')
            numbers.append(self.client.run('return nil')['sequence'])
            thread.join()
        self.assertEqual(numbers, [8, 9, 10])

    def test_query_decodes_json(self):
        thread = self.answer(0, 3, b'{"a":1}')
        self.assertEqual(self.client.query('return {a=1}'), {'a': 1})
        thread.join()
        self.assertIn('__s7enc', self.seen)

    def test_timeout(self):
        with self.assertRaises(TimeoutError):
            self.client.run('return 1', timeout=0.1)


if __name__ == '__main__':
    unittest.main()
