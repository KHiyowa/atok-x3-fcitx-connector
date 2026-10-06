#!/usr/bin/env python3
"""Product-free successful-output selection and GUI wrapper preparation tests."""
import importlib.util
import json
import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('trial_assets', ROOT / 'tools/settings/trial_assets.py')
assets = importlib.util.module_from_spec(spec)
spec.loader.exec_module(assets)


class AssetTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='settings assets ')
        self.external = pathlib.Path(self.temp.name)
        self.base = self.external / 'connector-settings'
        self.base.mkdir()
        self.good = self.output('check-good')

    def tearDown(self):
        self.temp.cleanup()

    def output(self, name):
        directory = self.base / name
        directory.mkdir()
        (directory / 'schema.json').write_text('{}')
        (directory / 'policy.bin').write_bytes(b'fixture-only')
        return directory

    def test_missing_record_and_successful_pair(self):
        with self.assertRaises(OSError):
            assets.resolve(self.external)
        assets.record(self.external, self.good)
        self.output('check-newer-but-unverified')
        self.assertEqual(assets.resolve(self.external), self.good)
        other = self.output('check-other')
        assets.record(self.external, other)
        self.assertEqual(assets.resolve(self.external), other)
        self.assertTrue(self.good.is_dir())

    def test_modified_or_missing_files(self):
        assets.record(self.external, self.good)
        (self.good / 'policy.bin').write_bytes(b'changed')
        with self.assertRaises(ValueError):
            assets.resolve(self.external)
        (self.good / 'policy.bin').unlink()
        with self.assertRaises(ValueError):
            assets.resolve(self.external)

    def test_incomplete_check_does_not_replace_success(self):
        assets.record(self.external, self.good)
        incomplete = self.base / 'check-incomplete'; incomplete.mkdir()
        (incomplete / 'schema.json').write_text('{}')
        with self.assertRaises(ValueError):
            assets.record(self.external, incomplete)
        self.assertEqual(assets.resolve(self.external), self.good)

    def test_escape_and_symlink(self):
        assets.record(self.external, self.good)
        pointer = self.base / 'last-successful.json'
        data = json.loads(pointer.read_text()); data['directory'] = '../escape'
        pointer.write_text(json.dumps(data))
        with self.assertRaises(ValueError):
            assets.resolve(self.external)
        link = self.base / 'check-link'; link.symlink_to(self.good, target_is_directory=True)
        with self.assertRaises(ValueError):
            assets.record(self.external, link)

    def test_prepare_wrapper_uses_pair_without_starting_daemons(self):
        assets.record(self.external, self.good)
        # A source-only checkout may not have build outputs. Use dummy files,
        # not actual worker/addon binaries or the real Docker controller.
        repo = self.external / 'fixture-repo'
        for directory in ('tools/gui', 'tools/settings', 'build/worker', 'build/fcitx5'):
            (repo / directory).mkdir(parents=True)
        script = repo / 'tools/gui/start-settings-trial.sh'
        shutil.copyfile(ROOT / 'tools/gui/start-settings-trial.sh', script)
        shutil.copyfile(ROOT / 'tools/settings/trial_assets.py', repo / 'tools/settings/trial_assets.py')
        (repo / 'build/worker/atok-worker').touch()
        (repo / 'build/fcitx5/atokx3.so').touch()
        env = os.environ.copy()
        env.update(ATOK_EXTERNAL_DIR=str(self.external), ATOK_SETTINGS_SCHEMA='/wrong',
                   ATOK_SETTINGS_POLICY='/wrong', ATOK_SETTINGS_PYTHON='/not-installed')
        result = subprocess.run(['sh', str(script), '--prepare-only'],
                                env=env, text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn(str(self.good / 'schema.json'), result.stdout)
        self.assertIn(str(self.good / 'policy.bin'), result.stdout)
        self.assertNotIn('/wrong', result.stdout)
        pointer = self.base / 'last-successful.json'; pointer.unlink()
        (repo / 'tools/docker').mkdir()
        controller = repo / 'tools/docker/check-settings.sh'
        controller.write_text('exit 42\n')
        result = subprocess.run(['sh', str(script), '--prepare-only'],
                                env=env, text=True, capture_output=True)
        self.assertEqual(result.returncode, 42)
        self.assertFalse(pointer.exists())
        controller.write_text(
            'set -eu\nroot=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)\n'
            'python3 "$root/tools/settings/trial_assets.py" record "$ATOK_EXTERNAL_DIR" '
            '"$ATOK_EXTERNAL_DIR/connector-settings/check-good"\n')
        result = subprocess.run(['sh', str(script), '--prepare-only'],
                                env=env, text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('Preparing and checking', result.stdout)
        self.assertEqual(assets.resolve(self.external), self.good)


if __name__ == '__main__':
    unittest.main()
