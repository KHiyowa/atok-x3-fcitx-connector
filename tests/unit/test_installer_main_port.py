"""Packaging must follow current main, not resurrect the removed Qt broker.

All inputs here are synthetic bytes, never product assets or user dictionaries.
Run inside the development container.
"""
import hashlib
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]


class InstallerMainPort(unittest.TestCase):
    def test_install_paths_follow_cmake_multiarch_metadata(self):
        spec = importlib.util.spec_from_file_location('ported_installer', ROOT / 'tools/package/install_system.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with tempfile.TemporaryDirectory(prefix='installer-paths-') as directory:
            scratch = Path(directory)
            module.ROOT = scratch
            metadata = scratch / 'build/fcitx5/atokx3-install-paths.txt'
            metadata.parent.mkdir(parents=True)
            expected = {'FCITX_ADDON_DIR': '/usr/lib/x86_64-linux-gnu/fcitx5',
                        'FCITX_DATA_DIR': '/usr/share/fcitx5',
                        'LIBDIR': '/usr/lib/x86_64-linux-gnu', 'DATADIR': '/usr/share'}
            metadata.write_text(''.join(key + '=' + value + '\n' for key, value in expected.items()))
            self.assertEqual(module.cmake_paths(), expected)
            metadata.write_text(''.join(key + '=' + value + '\n' for key, value in expected.items())
                                + 'LIBDIR=/tmp/overridden\n')
            with self.assertRaises(ValueError):
                module.cmake_paths()

    def test_stage_current_artifacts_without_legacy_settings_assets(self):
        with tempfile.TemporaryDirectory(prefix='installer-port-') as directory:
            scratch = Path(directory)
            external = scratch / 'external'
            files = {
                'root/opt/atokx3/lib/server/atokx3core.so': b'base-core',
                'root/opt/atokx3/lib/server/atokx3de.so': b'base-de',
                'root/opt/atokx3/share/systemdic/synthetic.dic': b'synthetic',
                'root/etc/opt/atokx3/atokx3server.cf': b'synthetic-config',
                'root/usr/lib/iiim/le/atokx3/atokx3.so': b'synthetic-le',
                'update/opt/atokx3/lib/server/atokx3core.so': b'updated-core',
                'update/opt/atokx3/lib/server/atokx3de.so': b'updated-de',
            }
            for relative, content in files.items():
                path = external / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content)
            addon, worker = scratch / 'addon.so', scratch / 'worker'
            addon.write_bytes(b'synthetic-addon')
            worker.write_bytes(b'synthetic-worker')
            destination = scratch / 'stage'
            command = [sys.executable, str(ROOT / 'tools/package/stage_runtime.py'),
                       str(external), str(destination), '--addon', str(addon),
                       '--worker', str(worker)]
            dry = subprocess.run(command + ['--dry-run'], capture_output=True, text=True)
            self.assertEqual(dry.returncode, 0, dry.stdout + dry.stderr)
            self.assertFalse(destination.exists())
            result = subprocess.run(command, capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual((destination / 'usr/lib/atokx3/atok-worker').read_bytes(), worker.read_bytes())
            self.assertEqual((destination / 'opt/atokx3/lib/server/atokx3core.so').read_bytes(), b'updated-core')
            paths = [str(path.relative_to(destination)) for path in destination.rglob('*')]
            for forbidden in ('qt_settings.py', 'schema.json', 'policy.bin', 'launch_fcitx.py'):
                self.assertFalse(any(Path(path).name == forbidden for path in paths), forbidden)
            manifest = destination / 'STAGING-MANIFEST.txt'
            self.assertTrue(manifest.is_file())
            before = hashlib.sha256(manifest.read_bytes()).hexdigest()
            refused = subprocess.run(command, capture_output=True, text=True)
            self.assertNotEqual(refused.returncode, 0)
            self.assertEqual(hashlib.sha256(manifest.read_bytes()).hexdigest(), before)

    def test_stage_rejects_symlink_destination_without_touching_target(self):
        with tempfile.TemporaryDirectory(prefix='installer-port-link-') as directory:
            scratch = Path(directory)
            target = scratch / 'untouched'
            target.mkdir()
            marker = target / 'marker'
            marker.write_text('keep')
            link = scratch / 'stage'
            link.symlink_to(target, target_is_directory=True)
            result = subprocess.run([sys.executable, str(ROOT / 'tools/package/stage_runtime.py'),
                                     str(scratch / 'missing-assets'), str(link)], capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(marker.read_text(), 'keep')


if __name__ == '__main__':
    unittest.main()
