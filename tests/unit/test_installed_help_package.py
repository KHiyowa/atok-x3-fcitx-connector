"""Synthetic staging and install ownership for the installed ATOK help tree."""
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
        'installed_help_installer_test', ROOT / 'tools/package/install_system.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class InstalledHelpPackage(unittest.TestCase):
    def make_external(self, parent, with_main=True, symlink_help=False):
        external = parent / 'external'
        contents = {
            'root/opt/atokx3/lib/server/atokx3core.so': b'base-core',
            'root/opt/atokx3/lib/server/atokx3de.so': b'base-de',
            'root/opt/atokx3/share/synthetic': b'data',
            'root/etc/opt/atokx3/synthetic': b'config',
            'root/usr/lib/iiim/le/atokx3/atokx3.so': b'le',
            'root/opt/atokx3/lib/client/xaux/PropertyAux': b'product-gui',
            'root/opt/atokx3/lib/client/xaux/DicUTAux': b'product-dicut',
            'update/opt/atokx3/lib/server/atokx3core.so': b'up-core',
            'update/opt/atokx3/lib/server/atokx3de.so': b'up-de',
        }
        if with_main:
            contents['root/opt/atokx3/doc/help/main.html'] = b'<html>main</html>'
        contents['root/opt/atokx3/doc/help/topic/topic.html'] = b'<html>topic</html>'
        for relative, data in contents.items():
            path = external / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        if symlink_help:
            help_tree = external / 'root/opt/atokx3/doc/help'
            outside = parent / 'outside-help'
            outside.mkdir()
            (outside / 'main.html').write_bytes(b'outside')
            # Replace the real tree with a link so stage_runtime must refuse it.
            for path in sorted(help_tree.rglob('*'), reverse=True):
                if path.is_file():
                    path.unlink()
            for path in sorted(help_tree.rglob('*'), reverse=True):
                if path.is_dir():
                    path.rmdir()
            help_tree.rmdir()
            help_tree.symlink_to(outside, target_is_directory=True)
        bridge = parent / 'bridge'
        bridge.mkdir()
        for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1'):
            path = bridge / name
            path.write_bytes(('synthetic-' + name).encode())
            path.chmod(0o700)
        addon, worker = parent / 'addon.so', parent / 'worker'
        addon.write_bytes(b'addon')
        worker.write_bytes(b'worker')
        return external, bridge, addon, worker

    def stage(self, parent, with_help=True, **kwargs):
        external, bridge, addon, worker = self.make_external(parent, **kwargs)
        destination = parent / ('stage-help' if with_help else 'stage-no-help')
        command = [sys.executable, str(ROOT / 'tools/package/stage_runtime.py'),
                   str(external), str(destination), '--addon', str(addon),
                   '--worker', str(worker), '--with-gtk2',
                   '--propertyaux-bridge', str(bridge),
                   '--lib-dir', '/usr/lib/x86_64-linux-gnu',
                   '--fcitx-addon-dir', '/usr/lib/x86_64-linux-gnu/fcitx5']
        if with_help:
            command.append('--with-help')
        return subprocess.run(command, text=True, capture_output=True), destination, external

    def test_stage_with_help_copies_only_external_doc_and_fixed_opener(self):
        with tempfile.TemporaryDirectory(prefix='installed-help-stage-') as temporary:
            parent = Path(temporary)
            result, destination, external = self.stage(parent)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual((destination / 'opt/atokx3/doc/help/main.html').read_bytes(),
                             (external / 'root/opt/atokx3/doc/help/main.html').read_bytes())
            self.assertEqual((destination / 'opt/atokx3/doc/help/topic/topic.html').read_bytes(),
                             (external / 'root/opt/atokx3/doc/help/topic/topic.html').read_bytes())
            opener = destination / 'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'
            self.assertEqual(opener.read_bytes(), (ROOT / 'tools/package/help_opener.py').read_bytes())
            self.assertTrue(opener.stat().st_mode & 0o111)
            manifest = (destination / 'STAGING-MANIFEST.txt').read_text(encoding='utf-8')
            for relative in ('opt/atokx3/doc/help/main.html',
                             'opt/atokx3/doc/help/topic/topic.html',
                             'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'):
                self.assertIn(relative, manifest)

    def test_stage_without_help_keeps_the_fresh_trial_payload_unchanged(self):
        with tempfile.TemporaryDirectory(prefix='installed-help-off-') as temporary:
            result, destination, _external = self.stage(Path(temporary), with_help=False)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertFalse((destination / 'opt/atokx3/doc').exists())
            self.assertFalse((destination / 'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener').exists())

    def test_stage_refuses_missing_entry_or_symlinked_help_tree(self):
        with tempfile.TemporaryDirectory(prefix='installed-help-missing-') as temporary:
            result, destination, _external = self.stage(Path(temporary), with_main=False)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('main.html', result.stderr)
            self.assertFalse(destination.exists())
        with tempfile.TemporaryDirectory(prefix='installed-help-symlink-') as temporary:
            result, destination, _external = self.stage(Path(temporary), symlink_help=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('help tree', result.stderr)
            self.assertFalse(destination.exists())

    def make_install_stage(self, parent, with_entry=True):
        stage = parent / 'stage'
        entry = stage / 'opt/atokx3/doc/help/main.html'
        entry.parent.mkdir(parents=True)
        if with_entry:
            entry.write_text('<html>main</html>', encoding='utf-8')
            entry.chmod(0o644)
        opener = stage / 'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'
        opener.parent.mkdir(parents=True)
        opener.write_text('#!/bin/sh\nexit 0\n', encoding='utf-8')
        opener.chmod(0o755)
        return stage

    def test_install_manifest_owns_help_and_uninstall_refuses_a_changed_page(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-install-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            root = parent / 'root'
            root.mkdir()
            installer.install(root, stage)
            page = root / 'opt/atokx3/doc/help/main.html'
            opener = root / 'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'
            self.assertEqual(page.read_bytes(), b'<html>main</html>')
            self.assertEqual(page.stat().st_mode & 0o777, 0o644)
            self.assertTrue(opener.stat().st_mode & 0o111)
            manifest = json.loads((root / 'var/lib/atokx3-fcitx/manifest.json').read_text())
            self.assertEqual({item['path'] for item in manifest['files']},
                             {'opt/atokx3/doc/help/main.html',
                              'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'})
            page.write_text('<html>changed</html>', encoding='utf-8')
            with self.assertRaises(ValueError):
                installer.uninstall(root, True)
            self.assertTrue(page.is_file())
            self.assertTrue(opener.is_file())
            self.assertTrue((root / 'var/lib/atokx3-fcitx/manifest.json').is_file())
            page.write_text('<html>main</html>', encoding='utf-8')
            installer.uninstall(root, True)
            self.assertFalse(page.exists())
            self.assertFalse(opener.exists())

    def test_install_refuses_collision_and_symlinked_parent_before_writing(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-collision-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            root = parent / 'root'
            root.mkdir()
            existing = root / 'opt/atokx3/doc/help/main.html'
            existing.parent.mkdir(parents=True)
            existing.write_text('keep', encoding='utf-8')
            with self.assertRaises(ValueError):
                installer.install(root, stage)
            self.assertEqual(existing.read_text(encoding='utf-8'), 'keep')
            self.assertFalse((root / 'var/lib/atokx3-fcitx/manifest.json').exists())
            self.assertFalse((root / 'usr/lib/x86_64-linux-gnu/atokx3').exists())

        with tempfile.TemporaryDirectory(prefix='installed-help-symlink-parent-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            root = parent / 'root'
            root.mkdir()
            outside = parent / 'outside'
            outside.mkdir()
            (root / 'opt/atokx3').mkdir(parents=True)
            (root / 'opt/atokx3/doc').symlink_to(outside, target_is_directory=True)
            with self.assertRaises(ValueError):
                installer.install(root, stage)
            self.assertEqual(list(outside.iterdir()), [])
            self.assertFalse((root / 'var/lib/atokx3-fcitx/manifest.json').exists())

    def test_install_rejects_an_opener_without_the_entry_page(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-incomplete-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent, with_entry=False)
            root = parent / 'root'
            root.mkdir()
            with self.assertRaises(ValueError):
                installer.install(root, stage)
            self.assertFalse((root / 'var/lib/atokx3-fcitx/manifest.json').exists())

    def test_install_rejects_symlinks_anywhere_in_the_staged_help_tree(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-tree-link-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            help_root = stage / 'opt/atokx3/doc/help'
            outside = parent / 'outside.html'
            outside.write_text('<html>outside</html>', encoding='utf-8')
            (help_root / 'linked.html').symlink_to(outside)
            root = parent / 'root'
            root.mkdir()
            with self.assertRaises(ValueError):
                installer.install(root, stage)
            self.assertEqual(outside.read_text(encoding='utf-8'), '<html>outside</html>')
            self.assertFalse((root / 'var/lib/atokx3-fcitx/manifest.json').exists())


if __name__ == '__main__':
    unittest.main()
