"""Cards without AMD's machine learning FSR get FSR 3.1 or 2.3, never 4.x (native/on12_fsr_selection.h).

The lists are what the SDK really offered (2026-12-25): AMD graphics in the processor and the
Windows software adapter offer 3.1.6 and 2.3.4 only. Compiles the shipped header, no SDK, no GPU.
"""
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools' / 'remaster'))
import assets_fixture  # noqa: E402

PROGRAM = r'''
#include "on12_fsr_selection.h"
#include <cstdio>
using namespace On12Graphics::Reconstruction;
// As FsrBackend::Initialize walks the plan: the first version offered and not refused runs.
int main(int count, char** a) {
    const std::vector<std::vector<std::string>> lists{{"3.1.6", "2.3.4"}, {"2.3.4", "3.1.6"}, {"3.1.6"}, {"2.3.4"}, {}, {"4.1.2", "3.1.6", "2.3.4"}};
    std::printf("[");
    for (size_t list = 0; list < lists.size(); ++list) for (int wanted = 0; wanted < 4; ++wanted) for (unsigned refused = 0; refused < 2; ++refused) {
        std::vector<FsrSkip> skipped; std::string runs;
        for (const auto& step : PlanFsr(lists[list], static_cast<FsrSelection>(wanted))) {
            if (!step.offered) { skipped.push_back({step.family, 0}); continue; }
            if (refused && step.family == 3) { skipped.push_back({step.family, 1}); continue; }
            runs = lists[list][step.index]; break;
        }
        std::printf("%s[%zu,%d,%u,\"%s\",\"%s\"]", list || wanted || refused ? "," : "", list, wanted, refused, runs.c_str(), FsrDescription(runs, skipped).c_str());
    }
    std::printf("]\n"); return count > 1 && a[1][0] == 'x';
}
'''


class SelectionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            environment = assets_fixture.compiler()
        except (OSError, subprocess.CalledProcessError, StopIteration, IndexError, RuntimeError):
            raise unittest.SkipTest('No C++ compiler on this PC.')
        path = environment.get('Path', environment.get('PATH', ''))
        cl = next((str(Path(p) / 'cl.exe') for p in path.split(';') if p and (Path(p) / 'cl.exe').is_file()), None)
        if not cl:
            raise unittest.SkipTest('No C++ compiler on this PC.')
        with tempfile.TemporaryDirectory() as folder:
            source, program = Path(folder) / 'selection.cpp', Path(folder) / 'selection.exe'
            source.write_text(PROGRAM)
            subprocess.run([cl, '/nologo', '/std:c++17', '/EHsc', '/W4', '/WX', f'/I{ROOT / "native"}', str(source), f'/Fe:{program}', f'/Fo:{folder}/selection.obj'],
                           check=True, env=environment, capture_output=True)
            rows = json.loads(subprocess.run([str(program)], check=True, capture_output=True, text=True).stdout)
        cls.runs = {tuple(row[:3]): (row[3], row[4]) for row in rows}

    def test_without_machine_learning_only_31_or_23_runs(self):
        for (offer, wanted, refused), (runs, told) in self.runs.items():
            if offer < 4:
                with self.subTest(offer=offer, wanted=wanted, refused=refused):
                    self.assertIn(runs, ('3.1.6', '2.3.4') if not (offer == 2 and refused) else ('',))
                    self.assertFalse(runs.startswith('4'))

    def test_automatic_and_41_fall_to_31_then_23_and_say_why(self):
        for wanted in (0, 2):
            self.assertEqual(self.runs[0, wanted, 0], ('3.1.6', '3.1.6 (4.1 not offered)'))
            self.assertEqual(self.runs[0, wanted, 1], ('2.3.4', '2.3.4 (4.1 not offered, 3.1 failed 1)'))

    def test_manual_choice_is_kept(self):
        self.assertEqual(self.runs[0, 1, 0], ('3.1.6', '3.1.6'))
        self.assertEqual(self.runs[0, 3, 0], ('2.3.4', '2.3.4'))

    def test_nothing_offered_runs_nothing(self):
        self.assertTrue(all(self.runs[4, wanted, 0][0] == '' for wanted in range(4)))

    def test_41_runs_where_it_is_offered(self):
        self.assertEqual(self.runs[5, 0, 0][0], '4.1.2')

    def test_no_list_of_vendors_and_frame_generation_follows_the_upscaler(self):
        read = lambda name: (ROOT / 'native' / name).read_text(encoding='utf-8')
        for name in ('on12_fsr_selection.h', 'on12_fsr_backend.cpp', 'on12_frame_generation.cpp', 'on12_reconstruction_provider.cpp'):
            self.assertIsNone(re.search(r'vendor_?id|0x1002|0x10de|0x8086', read(name), re.I), name)
        # 3.1 and 2.3 never ask for the machine learning frame generation.
        self.assertIn('c.legacy=upscaler==3||upscaler==2;', read('on12_reconstruction_worker.cpp'))


if __name__ == '__main__':
    unittest.main()
