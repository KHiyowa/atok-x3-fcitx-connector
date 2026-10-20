"""Synthetic helper packaging: never install into the host or include product assets."""
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('detail_install_system', ROOT/'tools/package/install_system.py')
installer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


class DetailPackage(unittest.TestCase):
    def setUp(self):
        self.scratch = tempfile.TemporaryDirectory(prefix='detail-package-')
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
        self.addon, self.worker, self.viewer = (self.base/n for n in ('addon.so', 'worker', 'viewer'))
        for path in (self.addon, self.worker, self.viewer):
            path.write_bytes(b'synthetic-artifact')
            path.chmod(0o755)
        self.stage = self.base/'stage'

    def run_stage(self, *extra):
        return subprocess.run([sys.executable, str(ROOT/'tools/package/stage_runtime.py'),
            str(self.external), str(self.stage), '--addon', str(self.addon), '--worker', str(self.worker),
            '--lib-dir', '/usr/lib/x86_64-linux-gnu',
            '--fcitx-addon-dir', '/usr/lib/x86_64-linux-gnu/fcitx5', *map(str, extra)],
            text=True, capture_output=True)

    def test_optional_helper_omitted_by_default(self):
        result = self.run_stage()
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        self.assertFalse(list(self.stage.rglob('atok-detail-viewer')))

    def test_helper_staging_dry_run_install_and_uninstall(self):
        result = self.run_stage('--detail-viewer', self.viewer, '--dry-run')
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        self.assertIn('atok-detail-viewer', result.stdout)
        self.assertFalse(self.stage.exists())
        result = self.run_stage('--detail-viewer', self.viewer)
        self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
        relative = Path('usr/lib/x86_64-linux-gnu/atokx3/atok-detail-viewer')
        helper = self.stage/relative
        self.assertEqual(helper.read_bytes(), self.viewer.read_bytes())
        self.assertEqual(helper.stat().st_mode & 0o777, 0o755)
        self.assertIn(str(relative), (self.stage/'STAGING-MANIFEST.txt').read_text())
        target = self.base/'install-root'
        target.mkdir()
        store = target/'home/example/.local/share/atokx3/le-store/user-data'
        store.parent.mkdir(parents=True)
        store.write_bytes(b'preserve-user-data')
        installer.install(target, self.stage)
        self.assertEqual((target/relative).read_bytes(), self.viewer.read_bytes())
        installer.uninstall(target, True)
        self.assertFalse((target/relative).exists())
        self.assertEqual(store.read_bytes(), b'preserve-user-data')

    def test_missing_helper_rejected_before_writes(self):
        result = self.run_stage('--detail-viewer', self.base/'missing')
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.stage.exists())

    def test_symlink_helper_rejected_before_writes(self):
        alias = self.base/'alias'
        alias.symlink_to(self.viewer)
        result = self.run_stage('--detail-viewer', alias)
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse(self.stage.exists())


if __name__ == '__main__':
    unittest.main()
