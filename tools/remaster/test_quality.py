import unittest
from unittest import mock

import quality


class QualityTest(unittest.TestCase):
    def test_a_half_replaced_quality_is_named(self):
        self.assertEqual([quality.state(6, n) for n in (6, 0, 5)], ['covered', 'original', 'partly'])

    def test_an_empty_library_is_no_pass(self):
        with self.assertRaises(ValueError):
            quality.state(0, 0)

    def test_the_command_fails_for_a_half_replaced_quality(self):
        for covered, code in ((4, 0), (0, 0), (3, 1)):
            with mock.patch.object(quality, 'survey', return_value=dict(Low=dict(Water=[2, min(covered, 2)], Cliff=[2, max(covered - 2, 0)]))), mock.patch('builtins.print'):
                self.assertEqual(quality.main(['--archive', 'archive', __file__]), code)


if __name__ == '__main__':
    unittest.main()
