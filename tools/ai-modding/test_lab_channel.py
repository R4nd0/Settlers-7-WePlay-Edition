"""The memory channel finds complete marked blocks and writes streams in order."""
import ctypes as C
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lab_channel

WHOLE_PROCESS = 1 << 47  # This test process is 64-bit; the game is not.


def block(sequence, stream, text, origin=b'1a2b'):
    body = f'{stream}\n{text}'.encode()
    return C.create_string_buffer(b'KFTEL|%s|%d|%d|' % (origin, sequence, len(body)) + body)


class LabChannelTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        root = Path(self.directory.name)
        self.outputs = {'scores': root / 'scores.csv', 'telemetry': root / 'telemetry.csv'}
        self.process = C.c_void_p(-1)  # GetCurrentProcess pseudo handle

    def tearDown(self):
        self.directory.cleanup()

    def test_scan_reads_blocks_from_process_memory(self):
        kept = [block(900001, 'scores', 'start,0\n'), block(900002, 'telemetry', 'player,0,1,3,Kingfredo\n')]
        found = lab_channel.scan(self.process, WHOLE_PROCESS)
        self.assertEqual(found[('1a2b', 900001)], ('scores', 'start,0\n'))
        self.assertEqual(found[('1a2b', 900002)], ('telemetry', 'player,0,1,3,Kingfredo\n'))
        del kept

    def test_truncated_block_is_ignored(self):
        broken = C.create_string_buffer(b'KFTEL|1a2b|900010|50|scores\nshort')
        self.assertNotIn(('1a2b', 900010), lab_channel.scan(self.process, WHOLE_PROCESS))
        del broken

    def test_channel_orders_each_origin_and_waits_for_gaps(self):
        channel = lab_channel.Channel(self.outputs)
        channel.pending = {('a', 1): ('scores', 'a\n'), ('a', 3): ('telemetry', 'c\n'),
                           ('b', 1): ('debug', 'other state\n')}
        self.assertEqual(channel.flush(), ['scores'])
        self.assertEqual(channel.next, {'a': 2, 'b': 2})
        channel.pending[('a', 2)] = ('telemetry', 'b\n')
        self.assertEqual(channel.flush(), ['telemetry', 'telemetry'])
        self.assertEqual(self.outputs['telemetry'].read_text(), 'b\nc\n')
        self.assertEqual(channel.missing, 0)

    def test_final_flush_skips_lost_blocks(self):
        channel = lab_channel.Channel(self.outputs)
        channel.pending = {('a', 1): ('scores', 'a\n'), ('a', 4): ('scores', 'd\n')}
        channel.flush(final=True)
        self.assertEqual(self.outputs['scores'].read_text(), 'a\nd\n')
        self.assertEqual(channel.missing, 2)

    def test_gap_of_a_sparse_stream_is_skipped_after_a_while(self):
        now = [100.0]
        channel = lab_channel.Channel(self.outputs, clock=lambda: now[0])
        channel.pending = {('a', 1): ('scores', 'a\n'), ('a', 3): ('scores', 'c\n')}
        self.assertEqual(channel.flush(), ['scores'])
        now[0] += channel.GAP_SECONDS - 1
        self.assertEqual(channel.flush(), [])
        now[0] += 1
        self.assertEqual(channel.flush(), ['scores'])
        self.assertEqual(self.outputs['scores'].read_text(), 'a\nc\n')
        self.assertEqual(channel.missing, 1)
        channel.pending[('a', 4)] = ('scores', 'd\n')
        self.assertEqual(channel.flush(), ['scores'])


if __name__ == '__main__':
    unittest.main()
