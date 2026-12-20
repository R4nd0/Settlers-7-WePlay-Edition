"""A game start is refused only at critical commit pressure, never for little free physical RAM."""
import importlib.util
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / 'tools/installer'), str(ROOT / 'tools/gold'), str(ROOT / 'work/python-libs')]
import desktop_backend
import isolated_process

GIB = 1024**3


def load_gold_bootstrap():
    spec = importlib.util.spec_from_file_location('gold_bootstrap_memory', ROOT / 'tools/gold/bootstrap.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class StartMemoryTests(unittest.TestCase):
    def check(self, module):
        memory = module.Memory()
        # rc4.18-dev.16 field case: 1.2 GB free RAM (kernel pools held 40 GB), 10 GB free commit.
        memory.available, memory.available_page = int(1.2 * GIB), 10 * GIB
        module.check_start_memory(memory)
        memory.available, memory.available_page = 0, GIB + 1
        module.check_start_memory(memory)
        for commit in (GIB, GIB // 2, 0):
            memory.available, memory.available_page = 16 * GIB, commit
            with self.subTest(commit=commit), self.assertRaises(RuntimeError) as failure:
                module.check_start_memory(memory)
            self.assertEqual(desktop_backend.error_code(failure.exception), 'memory_commit_low')

    def test_history_and_steam_start(self):
        self.check(isolated_process)

    def test_gold_start(self):
        self.check(load_gold_bootstrap())


if __name__ == '__main__':
    unittest.main()
