"""Synthetic staging and install ownership for the installed ATOK help tree."""
import importlib.util
import json
import os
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
    def test_help_opener_prefers_public_tree_and_preserves_environment_contract(self):
        spec = importlib.util.spec_from_file_location(
            'installed_help_opener_test', ROOT / 'tools/package/help_opener.py')
        opener = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(opener)
        with tempfile.TemporaryDirectory(prefix='help-opener-public-') as temporary:
            root = Path(temporary) / 'public'
            (root / 'help/topic').mkdir(parents=True)
            (root / 'information').mkdir()
            root.chmod(0o755)
            for name in ('help/main.html', 'help/upside.html', 'help/topic/topic.html',
                         'help/style.css', 'help/image.gif', 'information/license.html'):
                path = root / name
                path.write_bytes(b'safe')
                path.chmod(0o644)
            for path in (root / 'help', root / 'help/topic', root / 'information'):
                path.chmod(0o755)
            opener.PUBLIC_DOC_ROOT = root
            opener.XDG_OPEN_CANDIDATES = ('/bin/true',)
            calls = []
            result = opener.open_help(environment={'DISPLAY': ':77', 'LD_PRELOAD': '/bad.so'},
                                      spawn=lambda *args, **kwargs: calls.append((args, kwargs)))
            self.assertEqual(result, 0)
            self.assertEqual(calls[0][0][0], [str(Path('/bin/true').resolve()),
                                               (root / 'help/main.html').as_uri()])
            self.assertEqual(calls[0][1]['env'], {'DISPLAY': ':77'})
            self.assertTrue(calls[0][1]['start_new_session'])

    def test_help_opener_rejects_unsafe_public_sibling_without_legacy_fallback(self):
        spec = importlib.util.spec_from_file_location(
            'installed_help_opener_unsafe_test', ROOT / 'tools/package/help_opener.py')
        opener = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(opener)
        with tempfile.TemporaryDirectory(prefix='help-opener-unsafe-') as temporary:
            parent = Path(temporary)
            public = parent / 'public'
            public.mkdir()
            public.chmod(0o755)
            (public / 'main.html').write_text('main')
            outside = parent / 'outside.html'
            outside.write_text('outside')
            (public / 'sibling.html').symlink_to(outside)
            (public / 'main.html').chmod(0o644)
            opener.PUBLIC_DOC_ROOT = public
            opener.XDG_OPEN_CANDIDATES = ('/bin/true',)
            with self.assertRaises(opener.HelpError):
                opener._validated_help_page(public)
            with self.assertRaises(opener.HelpError):
                opener.open_help(spawn=lambda *args, **kwargs: self.fail('unsafe public tree was opened'))

    def test_help_opener_rejects_hardlinks_special_files_writable_and_foreign_owner(self):
        spec = importlib.util.spec_from_file_location(
            'installed_help_opener_tree_test', ROOT / 'tools/package/help_opener.py')
        opener = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(opener)
        with tempfile.TemporaryDirectory(prefix='help-opener-hardlink-') as temporary:
            root = Path(temporary) / 'public'
            root.mkdir()
            root.chmod(0o755)
            entry = root / 'main.html'
            entry.write_text('safe')
            entry.chmod(0o644)
            alias = root / 'alias.html'
            os.link(entry, alias)
            with self.assertRaises(opener.HelpError):
                opener._validated_help_page(root)
            alias.unlink()
            special = root / 'pipe'
            os.mkfifo(special)
            with self.assertRaises(opener.HelpError):
                opener._validated_help_page(root)
            special.unlink()
            entry.chmod(0o664)
            with self.assertRaises(opener.HelpError):
                opener._validated_help_page(root)
            entry.chmod(0o644)
            getuid = os.getuid
            actual_uid = getuid()
            if actual_uid != 0:
                opener.os.getuid = lambda: actual_uid + 1
                try:
                    with self.assertRaises(opener.HelpError):
                        opener._validated_help_page(root)
                finally:
                    opener.os.getuid = getuid

    def test_help_stage_validation_covers_local_and_lib64_layouts(self):
        installer = load_installer()
        for libdir in ('usr/local/lib', 'usr/lib64'):
            with self.subTest(libdir=libdir), tempfile.TemporaryDirectory(prefix='help-layout-') as temporary:
                stage = Path(temporary)
                opener = stage / libdir / 'atokx3/atokx3-help-opener'
                opener.parent.mkdir(parents=True)
                opener.write_text('#!/bin/sh\n', encoding='utf-8')
                opener.chmod(0o755)
                with self.assertRaises(ValueError):
                    installer.validate_help_stage(stage)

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
            'root/opt/atokx3/doc/information/license.html': b'<html>license</html>',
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
            path.chmod(0o644)
        for path in sorted(external.rglob('*'), reverse=True):
            if path.is_dir():
                path.chmod(0o755)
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
        # Synthetic addon models the exact compiled constant, without depending
        # on an ELF build for the stage-copy tests.
        addon.write_bytes(b'addon\0/usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener\0')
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
            self.assertFalse((destination / 'opt/atokx3/doc').exists(),
                             'product documentation must only be staged under /usr/share/doc/atokx3')
            self.assertFalse((destination / 'opt/atokx3/doc').exists())
            for relative in ('help/main.html', 'help/topic/topic.html', 'information/license.html'):
                self.assertEqual((destination / 'usr/share/doc/atokx3' / relative).read_bytes(),
                                 (external / 'root/opt/atokx3/doc' / relative).read_bytes())
            opener = destination / 'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'
            self.assertEqual(opener.read_bytes(), (ROOT / 'tools/package/help_opener.py').read_bytes())
            self.assertTrue(opener.stat().st_mode & 0o111)
            manifest = (destination / 'STAGING-MANIFEST.txt').read_text(encoding='utf-8')
            for relative in (
                             'usr/share/doc/atokx3/help/main.html',
                             'usr/share/doc/atokx3/information/license.html',
                             'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'):
                self.assertIn(relative, manifest)

    def test_stage_without_help_keeps_the_fresh_trial_payload_unchanged(self):
        with tempfile.TemporaryDirectory(prefix='installed-help-off-') as temporary:
            result, destination, _external = self.stage(Path(temporary), with_help=False)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertFalse((destination / 'opt/atokx3/doc').exists())
            self.assertFalse((destination / 'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener').exists())

    def test_stage_rejects_old_addon_and_libdir_mismatch_only_when_help_is_enabled(self):
        with tempfile.TemporaryDirectory(prefix='installed-help-old-addon-') as temporary:
            parent = Path(temporary)
            external, bridge, addon, worker = self.make_external(parent)
            addon.write_bytes(b'old addon built before installed Help')
            destination = parent / 'stage'
            command = [sys.executable, str(ROOT / 'tools/package/stage_runtime.py'),
                       str(external), str(destination), '--addon', str(addon), '--worker', str(worker),
                       '--with-gtk2', '--propertyaux-bridge', str(bridge), '--with-help',
                       '--lib-dir', '/usr/lib64', '--fcitx-addon-dir', '/usr/lib64/fcitx5']
            result = subprocess.run(command, text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('does not embed the configured staged help opener path', result.stderr)
            self.assertFalse(destination.exists())
            # A no-Help fresh/synthetic stage does not require the new addon constant.
            command.remove('--with-help')
            result = subprocess.run(command, text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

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
        entry = stage / 'usr/share/doc/atokx3/help/main.html'
        entry.parent.mkdir(parents=True)
        if with_entry:
            entry.write_text('<html>main</html>', encoding='utf-8')
            entry.chmod(0o644)
            license_page = stage / 'usr/share/doc/atokx3/information/license.html'
            license_page.parent.mkdir(parents=True)
            license_page.write_text('<html>license</html>', encoding='utf-8')
            license_page.chmod(0o644)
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
            page = root / 'usr/share/doc/atokx3/help/main.html'
            opener = root / 'usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener'
            self.assertEqual(page.read_bytes(), b'<html>main</html>')
            self.assertEqual(page.stat().st_mode & 0o777, 0o644)
            self.assertTrue(opener.stat().st_mode & 0o111)
            manifest = json.loads((root / 'var/lib/atokx3-fcitx/manifest.json').read_text())
            self.assertEqual({item['path'] for item in manifest['files']},
                             {'usr/share/doc/atokx3/help/main.html',
                              'usr/share/doc/atokx3/information/license.html',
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
            existing = root / 'usr/share/doc/atokx3/help/main.html'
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
            (root / 'usr/share/doc').mkdir(parents=True)
            (root / 'usr/share/doc/atokx3').symlink_to(outside, target_is_directory=True)
            with self.assertRaises(ValueError):
                installer.install(root, stage)
            self.assertEqual(list(outside.iterdir()), [])
            self.assertFalse((root / 'var/lib/atokx3-fcitx/manifest.json').exists())

    def test_install_preserves_existing_opt_documentation_sentinel(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-opt-sentinel-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            root = parent / 'root'
            sentinel = root / 'opt/atokx3/doc/help/main.html'
            sentinel.parent.mkdir(parents=True)
            sentinel.write_text('user-owned legacy documentation', encoding='utf-8')
            installer.install(root, stage)
            self.assertEqual(sentinel.read_text(encoding='utf-8'), 'user-owned legacy documentation')
            self.assertTrue((root / 'usr/share/doc/atokx3/help/main.html').is_file())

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

    def test_install_rejects_addon_opener_path_mismatch(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-mismatch-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            addon = stage / 'usr/lib/x86_64-linux-gnu/fcitx5/atokx3.so'
            addon.parent.mkdir(parents=True)
            addon.write_bytes(b'old-addon-without-current-help-path')
            root = parent / 'root'
            root.mkdir()
            with self.assertRaisesRegex(ValueError, 'Help path does not match'):
                installer.install(root, stage)
            self.assertFalse((root / 'var/lib/atokx3-fcitx/manifest.json').exists())

    def test_complete_stage_with_fcitx_addon_and_le_same_basename_validates(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-le-name-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            addon = stage / 'usr/lib/x86_64-linux-gnu/fcitx5/atokx3.so'
            addon.parent.mkdir(parents=True)
            addon.write_bytes(b'ELF addon\0/usr/lib/x86_64-linux-gnu/atokx3/atokx3-help-opener\0')
            le = stage / 'usr/lib/iiim/le/atokx3/atokx3.so'
            le.parent.mkdir(parents=True)
            le.write_bytes(b'32-bit product LE')
            installer.validate_help_stage(stage)
            root = parent / 'root'
            root.mkdir()
            installer.install(root, stage)
            self.assertEqual((root / 'usr/lib/iiim/le/atokx3/atokx3.so').read_bytes(),
                             b'32-bit product LE')

    def test_install_rejects_symlinks_anywhere_in_the_staged_help_tree(self):
        installer = load_installer()
        with tempfile.TemporaryDirectory(prefix='installed-help-tree-link-') as temporary:
            parent = Path(temporary)
            stage = self.make_install_stage(parent)
            help_root = stage / 'usr/share/doc/atokx3/help'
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
