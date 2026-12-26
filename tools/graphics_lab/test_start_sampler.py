"""The sampler on a small 32-bit process of its own: a sleeping window-less host, named system calls, shares over time."""
import os
from pathlib import Path
import subprocess
import time
import unittest

from tools.graphics_lab import start_sampler


class StartSamplerTests(unittest.TestCase):
    def test_exports_and_names(self):
        table = start_sampler.exports(Path(os.environ['SystemRoot']) / 'SysWOW64/ntdll.dll')
        start = dict((name, rva) for rva, name in table)['NtDelayExecution']
        self.assertEqual(start_sampler.named(table, start + 12), 'NtDelayExecution')

    def test_sleeping_process(self):
        shell = Path(os.environ['SystemRoot']) / 'SysWOW64/ping.exe'
        with subprocess.Popen([str(shell), '-n', '4', '127.0.0.1'], stdout=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW) as process:
            try:
                time.sleep(.4)
                sampler = start_sampler.Sampler(process.pid, min(start_sampler.threads_of(process.pid)))
                begin = time.monotonic()
                sampler.start()
                time.sleep(1.2)
                rows = sampler.stop()
                self.assertIsNone(process.poll())
            finally:
                process.kill()
        self.assertIsNone(sampler.error)
        result = start_sampler.summary(rows, begin, time.monotonic())
        self.assertGreater(result['samples'], 40)
        self.assertGreater(result['waiting'], 90)
        self.assertTrue(all('!Nt' in call for _, call in result['calls']))


if __name__ == '__main__':
    unittest.main()
