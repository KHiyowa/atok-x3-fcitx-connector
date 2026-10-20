"""Installed staging includes the DicUT asset and system install validates it."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


def load_installer():
    spec = importlib.util.spec_from_file_location(
        'installed_dicut_installer_test', ROOT / 'tools/package/install_system.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class InstalledDicUTPackage(unittest.TestCase):
    def make_external(self, parent, with_dicut=True):
        external = parent / ('external-dicut' if with_dicut else 'external-no-dicut')
        contents = {
            'root/opt/atokx3/lib/server/atokx3core.so': b'base-core',
            'root/opt/atokx3/lib/server/atokx3de.so': b'base-de',
            'root/opt/atokx3/share/synthetic': b'data',
            'root/etc/opt/atokx3/synthetic': b'config',
            'root/usr/lib/iiim/le/atokx3/atokx3.so': b'le',
            'root/opt/atokx3/lib/client/xaux/PropertyAux': b'product-gui',
            'root/opt/atokx3/lib/client/libsynthetic.so': b'client-library',
            'update/opt/atokx3/lib/server/atokx3core.so': b'up-core',
            'update/opt/atokx3/lib/server/atokx3de.so': b'up-de',
        }
        if with_dicut:
            contents['root/opt/atokx3/lib/client/xaux/DicUTAux'] = b'product-dicut'
        for relative, data in contents.items():
            path = external / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        bridge = parent / ('bridge-dicut' if with_dicut else 'bridge-no-dicut')
        bridge.mkdir()
        for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1'):
            path = bridge / name
            path.write_bytes(('synthetic-' + name).encode())
            path.chmod(0o700)
        addon, worker = parent / 'addon.so', parent / 'worker'
        addon.write_bytes(b'addon')
        worker.write_bytes(b'worker')
        return external, bridge, addon, worker

    def stage(self, parent, with_dicut=True):
        external, bridge, addon, worker = self.make_external(parent, with_dicut)
        destination = parent / ('stage-dicut' if with_dicut else 'stage-no-dicut')
        command = [sys.executable, str(ROOT / 'tools/package/stage_runtime.py'),
                   str(external), str(destination), '--addon', str(addon),
                   '--worker', str(worker), '--with-gtk2',
                   '--propertyaux-bridge', str(bridge),
                   '--lib-dir', '/usr/lib/x86_64-linux-gnu',
                   '--fcitx-addon-dir', '/usr/lib/x86_64-linux-gnu/fcitx5']
        return subprocess.run(command, text=True, capture_output=True), destination

    def test_stage_keeps_old_layout_and_ships_dicut(self):
        with tempfile.TemporaryDirectory(prefix='installed-dicut-package-') as temporary:
            parent = Path(temporary)
            result, destination = self.stage(parent)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            installed = destination / 'usr/lib/x86_64-linux-gnu/atokx3'
            self.assertEqual(
                (destination / 'opt/atokx3/lib/client/xaux/DicUTAux').read_bytes(),
                b'product-dicut')
            layout = json.loads((installed / 'installed-gui.json').read_text())
            self.assertEqual(layout['version'], 1)
            self.assertEqual(set(layout), {'version', 'bridge_dir', 'product_root'})
            load_installer().validate_gtk2_stage(destination)
            (destination / 'opt/atokx3/lib/client/xaux/DicUTAux').unlink()
            with self.assertRaises(ValueError):
                load_installer().validate_gtk2_stage(destination)

    def test_stage_refuses_a_payload_without_dicut(self):
        with tempfile.TemporaryDirectory(prefix='installed-dicut-missing-') as temporary:
            result, destination = self.stage(Path(temporary), with_dicut=False)
            self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
            self.assertIn('DicUTAux', result.stderr)
            self.assertFalse(destination.exists())


if __name__ == '__main__':
    unittest.main()
