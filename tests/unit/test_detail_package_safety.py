"""Safety boundaries for the optional Qt detail viewer packaging path.

Synthetic bytes only: no ATOK product assets, dictionaries or user data.
"""
from pathlib import Path
import importlib.util
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('detail_install_system_safety', ROOT/'tools/package/install_system.py')
installer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


class DetailPackageSafety(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory(prefix='detail-package-safety-')
        self.addCleanup(self.scratch.cleanup)
        self.base = Path(self.scratch.name)
        self.external = self.base/'external'
        for name in ('root/opt/atokx3/lib/server/atokx3core.so',
                     'root/opt/atokx3/lib/server/atokx3de.so',
                     'root/opt/atokx3/share/synthetic', 'root/etc/opt/atokx3/synthetic',
                     'root/usr/lib/iiim/le/atokx3/atokx3.so',
                     'update/opt/atokx3/lib/server/atokx3core.so',
                     'update/opt/atokx3/lib/server/atokx3de.so'):
            path = self.external/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b'synthetic-only')
        self.addon, self.worker = self.base/'addon.so', self.base/'worker'
        for path in (self.addon, self.worker):
            path.write_bytes(b'synthetic-artifact')
            path.chmod(0o755)
        self.stage = self.base/'stage'

    def run_stage(self, *extra):
        return subprocess.run([sys.executable, str(ROOT/'tools/package/stage_runtime.py'),
            str(self.external), str(self.stage), '--addon', str(self.addon), '--worker', str(self.worker),
            '--lib-dir', '/usr/lib/x86_64-linux-gnu',
            '--fcitx-addon-dir', '/usr/lib/x86_64-linux-gnu/fcitx5', *map(str, extra)],
            text=True, capture_output=True)

    def test_non_executable_helper_rejected_before_writes(self):
        helper = self.base/'viewer'
        helper.write_bytes(b'synthetic-artifact')
        helper.chmod(0o644)
        result = self.run_stage('--detail-viewer', helper)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('must be executable', result.stderr)
        self.assertFalse(self.stage.exists())

    def test_helper_with_symlinked_parent_directory_rejected_before_writes(self):
        real = self.base/'real'
        real.mkdir()
        helper = real/'viewer'
        helper.write_bytes(b'synthetic-artifact')
        helper.chmod(0o755)
        alias = self.base/'alias'
        alias.symlink_to(real, target_is_directory=True)
        result = self.run_stage('--detail-viewer', alias/'viewer')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('contains a symlink', result.stderr)
        self.assertFalse(self.stage.exists())

    def test_directory_helper_rejected_before_writes(self):
        result = self.run_stage('--detail-viewer', self.base)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('regular file', result.stderr)
        self.assertFalse(self.stage.exists())

    def test_helper_keeps_worker_mode_and_manifest_when_present(self):
        helper = self.base/'viewer'
        helper.write_bytes(b'synthetic-artifact')
        helper.chmod(0o700)
        result = self.run_stage('--detail-viewer', helper)
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        staged = self.stage/'usr/lib/x86_64-linux-gnu/atokx3/atok-detail-viewer'
        self.assertEqual(staged.stat().st_mode & 0o777, 0o755)
        manifest = (self.stage/'STAGING-MANIFEST.txt').read_text()
        self.assertIn('usr/lib/x86_64-linux-gnu/atokx3/atok-detail-viewer', manifest)

    def test_installer_rejects_non_executable_staged_helper_before_writes(self):
        stage = self.base/'handmade-stage'
        helper = stage/'usr/lib/x86_64-linux-gnu/atokx3/atok-detail-viewer'
        helper.parent.mkdir(parents=True)
        helper.write_bytes(b'synthetic-artifact')
        helper.chmod(0o644)
        target = self.base/'install-root'
        target.mkdir()
        with self.assertRaises(ValueError):
            installer.install(target, stage)
        self.assertEqual(list(target.iterdir()), [])


if __name__ == '__main__':
    unittest.main()
