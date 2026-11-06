"""Synthetic installed GTK2 bundle: no vendor binaries or real home data."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class InstalledGtk2Package(unittest.TestCase):
    def test_stage_installs_standalone_gui_and_bridge_with_multiarch_paths(self):
        with tempfile.TemporaryDirectory(prefix='gtk2-package-') as temporary:
            root = Path(temporary)
            external = root / 'external'
            contents = {
                'root/opt/atokx3/lib/server/atokx3core.so': b'base-core',
                'root/opt/atokx3/lib/server/atokx3de.so': b'base-de',
                'root/opt/atokx3/share/synthetic': b'data',
                'root/opt/atokx3/doc/help/main.html': b'<html>synthetic help</html>',
                'root/opt/atokx3/doc/help/section/topic.html': b'<html>synthetic topic</html>',
                'root/opt/atokx3/doc/information/license.html': b'<html>synthetic license</html>',
                'root/etc/opt/atokx3/synthetic': b'config',
                'root/usr/lib/iiim/le/atokx3/atokx3.so': b'le',
                'root/opt/atokx3/lib/client/xaux/PropertyAux': b'product-gui',
                'root/opt/atokx3/lib/client/xaux/DicUTAux': b'product-dicut',
                'root/opt/atokx3/lib/client/libsynthetic.so': b'client-library',
                'update/opt/atokx3/lib/server/atokx3core.so': b'up-core',
                'update/opt/atokx3/lib/server/atokx3de.so': b'up-de',
            }
            for relative, data in contents.items():
                path = external / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            bridge = root / 'bridge'
            bridge.mkdir()
            for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1'):
                (bridge / name).write_bytes(('synthetic-' + name).encode())
            addon, worker = root / 'addon.so', root / 'worker'
            # Model the helper constant compiled from this synthetic build's
            # configured LIBDIR; no vendor/production binary is involved.
            addon.write_bytes(b'addon\0/usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener\0')
            worker.write_bytes(b'worker')
            stage = root / 'stage'
            command = [sys.executable, str(ROOT / 'tools/package/stage_runtime.py'),
                       str(external), str(stage), '--addon', str(addon), '--worker', str(worker),
                       '--with-gtk2', '--with-help', '--propertyaux-bridge', str(bridge),
                       '--lib-dir', '/usr/lib/x86_64-linux-gnu',
                       '--fcitx-addon-dir', '/usr/lib/x86_64-linux-gnu/fcitx5']
            dry = subprocess.run(command + ['--dry-run'], text=True, capture_output=True)
            self.assertEqual(dry.returncode, 0, dry.stdout + dry.stderr)
            self.assertFalse(stage.exists())
            result = subprocess.run(command, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            installed = stage / 'usr/lib/x86_64-linux-gnu/atokx3'
            for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1'):
                self.assertEqual((installed / 'gtk2' / name).read_bytes(), (bridge / name).read_bytes())
            launcher = installed / 'atokx3-tool.py'
            self.assertTrue(launcher.is_file())
            # The script can at least parse options after relocation without the
            # source tree, Docker, the original build, or vendor assets present.
            help_result = subprocess.run([sys.executable, str(launcher), '--help'],
                                         text=True, capture_output=True, cwd=root)
            self.assertEqual(help_result.returncode, 0, help_result.stderr)
            for option in ('--socket', '--owner-pid', '--dry-run', '--read-only', '--check'):
                self.assertIn(option, help_result.stdout)
            self.assertEqual((stage / 'opt/atokx3/lib/client/xaux/PropertyAux').read_bytes(), b'product-gui')
            self.assertEqual((stage / 'opt/atokx3/lib/client/libsynthetic.so').read_bytes(), b'client-library')
            # Product help is sourced from the external /opt tree but must be
            # published only at the public system documentation path.
            self.assertFalse((stage / 'opt/atokx3/doc').exists(),
                             'product documentation must only be staged under /usr/share/doc/atokx3')
            for name in ('main.html', 'section/topic.html'):
                source = external / 'root/opt/atokx3/doc/help' / name
                target = stage / 'usr/share/doc/atokx3/help' / name
                self.assertEqual(target.read_bytes(), source.read_bytes())
                self.assertIn('usr/share/doc/atokx3/help/' + name,
                              (stage / 'STAGING-MANIFEST.txt').read_text())
            self.assertEqual((stage / 'usr/share/doc/atokx3/information/license.html').read_bytes(),
                             b'<html>synthetic license</html>')
            self.assertIn('usr/share/doc/atokx3/information/license.html',
                          (stage / 'STAGING-MANIFEST.txt').read_text())
            layout = json.loads((installed / 'installed-gui.json').read_text())
            self.assertEqual(layout['version'], 1)
            self.assertNotIn('tools/settings/qt_settings.py', (stage / 'STAGING-MANIFEST.txt').read_text())

    def test_installed_launcher_help_has_no_repository_or_docker_dependency(self):
        with tempfile.TemporaryDirectory(prefix='gtk2-launcher-') as temporary:
            source = ROOT / 'tools/package/installed_gui.py'
            self.assertTrue(source.is_file(), 'installed GUI launcher is missing')
            relocated = Path(temporary) / 'atokx3-tool.py'
            relocated.write_bytes(source.read_bytes())
            result = subprocess.run([sys.executable, str(relocated), '--help'], cwd=temporary,
                                    text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('--check', result.stdout)


if __name__ == '__main__':
    unittest.main()
