#!/usr/bin/env python3
"""User-invoked template helper: no system XKB or real Fcitx config writes."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


class KanaTemplateTest(unittest.TestCase):
    def test_create_and_no_overwrite(self):
        with tempfile.TemporaryDirectory(dir='/tmp/opencode') as directory:
            target = pathlib.Path(directory) / 'user' / 'kana.xkb'
            command = ['sh', str(ROOT / 'tools/gui/create-kana-keymap.sh'), str(target)]
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            original = target.read_bytes()
            self.assertEqual(original, (ROOT / 'data/kana-custom.xkb').read_bytes())
            self.assertNotEqual(subprocess.run(command, capture_output=True).returncode, 0)
            self.assertEqual(target.read_bytes(), original)
            link = pathlib.Path(directory) / 'link.xkb'
            link.symlink_to(target)
            self.assertNotEqual(subprocess.run(command[:-1] + [str(link)], capture_output=True).returncode, 0)
            self.assertEqual(target.read_bytes(), original)

    def test_relative_path_rejected(self):
        result = subprocess.run(['sh', str(ROOT / 'tools/gui/create-kana-keymap.sh'),
                                 'relative.xkb'], capture_output=True)
        self.assertNotEqual(result.returncode, 0)


if __name__ == '__main__':
    unittest.main()
