import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import run_bot_match as lab

platform = lab.game.platform


class LoadCopy(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        (self.root / 'Launcher').mkdir()
        self.helper = self.root / platform.POLICY_FILE
        self.other = self.root / 'other.dll'
        self.other.write_bytes(b'other')
        self.record = {platform.POLICY_FILE: 'recorded', 'other.dll': platform.content.digest(self.other)}
        (self.root / platform.RECORD).parent.mkdir(parents=True, exist_ok=True)
        (self.root / platform.RECORD).write_text(json.dumps({'files': self.record}), encoding='utf-8')

        def load(root):
            for name, expected in self.record.items():
                if platform.content.digest(root / name) != expected:
                    raise ValueError(name)
            return 'loaded'
        patch = mock.patch.object(platform, 'load', load)
        patch.start()
        self.addCleanup(patch.stop)

    def test_only_a_missing_helper_is_accepted(self):
        digest = platform.content.digest
        self.assertEqual(lab.load_copy(self.root), 'loaded')
        self.assertIs(platform.content.digest, digest)

    def test_a_changed_helper_is_refused(self):
        self.helper.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'weplay_network_policy'):
            lab.load_copy(self.root)

    def test_another_changed_file_is_refused(self):
        self.other.write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError, 'other.dll'):
            lab.load_copy(self.root)


if __name__ == '__main__':
    unittest.main()
