import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOL = Path(__file__).with_name('lease.py')
sys.path.insert(0, str(TOOL.parent))
import lease


class LeaseTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.path = Path(self.folder.name) / 'lease.lock'

    def test_second_holder_waits_and_gets_it_after_release(self):
        with open(self.path, 'a+b') as first, open(self.path, 'a+b') as second:
            self.assertTrue(lease.wait(first, 0, probe=list))
            self.assertFalse(lease.wait(second, 0, probe=list))
            lease.release(first)
            self.assertTrue(lease.wait(second, 0, probe=list))
            lease.release(second)

    def test_foreign_game_blocks_and_leaves_the_lock_free(self):
        with open(self.path, 'a+b') as first, open(self.path, 'a+b') as second:
            self.assertFalse(lease.wait(first, 0, probe=lambda: ['1']))
            self.assertTrue(lease.wait(second, 0, probe=list))
            lease.release(second)

    def test_killed_holder_frees_the_lock(self):
        code = ("import sys,time;sys.path.insert(0,sys.argv[1]);import lease;s=open(sys.argv[2],'a+b');"
                "lease.acquire(s);print('held',flush=True);time.sleep(60)")
        child = subprocess.Popen([sys.executable, '-c', code, str(TOOL.parent), str(self.path)], stdout=subprocess.PIPE, text=True)
        self.assertEqual(child.stdout.readline().strip(), 'held')
        with open(self.path, 'a+b') as other:
            self.assertFalse(lease.wait(other, 0, probe=list))
            child.kill()
            child.wait()
            child.stdout.close()
            self.assertTrue(lease.wait(other, 5, probe=list))
            lease.release(other)

    def test_who_asked_first_is_served_first(self):
        directory = Path(self.folder.name)
        with open(self.path, 'a+b') as early, open(self.path, 'a+b') as late, lease.ticket(directory, 'A') as first:
            with lease.ticket(directory, 'B') as second:
                self.assertEqual(lease.waiting(directory), ['A', 'B'])
                self.assertFalse(lease.wait(late, 0, probe=list, first=second))
                self.assertTrue(lease.wait(early, 0, probe=list, first=first))
                lease.release(early)
        self.assertEqual(lease.waiting(directory), [])

    def test_killed_waiter_leaves_the_queue(self):
        code = ("import sys,time;from pathlib import Path;sys.path.insert(0,sys.argv[1]);import lease;"
                "c=lease.ticket(Path(sys.argv[2]),'dead');c.__enter__();print('in',flush=True);time.sleep(60)")
        child = subprocess.Popen([sys.executable, '-c', code, str(TOOL.parent), self.folder.name], stdout=subprocess.PIPE, text=True)
        self.assertEqual(child.stdout.readline().strip(), 'in')
        self.assertEqual(lease.waiting(Path(self.folder.name)), ['dead'])
        child.kill()
        child.wait()
        child.stdout.close()
        self.assertEqual(lease.waiting(Path(self.folder.name)), [])

    def test_exit_code_passes_through(self):
        if lease.games():
            self.skipTest('a game is running')
        environment = dict(os.environ, S7_REMASTER_LEASE=self.folder.name)
        done = subprocess.run([sys.executable, str(TOOL), 'run', '--holder', 'T', '--wait', '0', '--', sys.executable, '-c', 'raise SystemExit(7)'], env=environment)
        self.assertEqual(done.returncode, 7)


if __name__ == '__main__':
    unittest.main()
