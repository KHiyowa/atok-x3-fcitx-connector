"""Fixed help page validation and the single xdg-open handoff."""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('help_opener', ROOT / 'tools/package/help_opener.py')
helper = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(helper)


class HelpOpener(unittest.TestCase):
    def make_tree(self, parent, name='help tree'):
        root = parent / name
        root.mkdir(mode=0o755)
        (root / 'help').mkdir(mode=0o755)
        entry = root / 'help' / 'main.html'
        entry.write_text('<html>synthetic help</html>', encoding='utf-8')
        entry.chmod(0o644)
        helper.PUBLIC_DOC_ROOT = root
        return root, entry

    def make_xdg_open(self, parent):
        opener = parent / 'xdg-open'
        opener.write_text('#!/bin/sh\nexit 0\n', encoding='utf-8')
        opener.chmod(0o755)
        return opener

    def test_valid_page_runs_exactly_one_fixed_xdg_open_with_safe_environment(self):
        with tempfile.TemporaryDirectory(prefix='help-opener-') as temporary:
            parent = Path(temporary)
            root, entry = self.make_tree(parent)
            xdg = self.make_xdg_open(parent)
            calls = []
            def spawn(argv, **kwargs):
                calls.append((argv, kwargs))
                return Mock()
            environment = {
                'HOME': '/home/synthetic', 'DISPLAY': ':0',
                'WAYLAND_DISPLAY': 'wayland-0', 'XAUTHORITY': '/run/user/1000/xauth',
                'XDG_RUNTIME_DIR': '/run/user/1000',
                'DBUS_SESSION_BUS_ADDRESS': 'unix:path=/run/user/1000/bus',
                'LD_PRELOAD': '/must/not/leak.so',
                'LD_LIBRARY_PATH': '/must/not/leak',
                'LD_AUDIT': '/must/not/audit.so',
                'LD_DEBUG': 'all',
                'UNCHANGED': 'kept',
            }
            old = helper.XDG_OPEN_CANDIDATES
            helper.XDG_OPEN_CANDIDATES = (str(xdg),)
            try:
                self.assertEqual(helper.open_help(environment=environment, spawn=spawn), 0)
            finally:
                helper.XDG_OPEN_CANDIDATES = old
            self.assertEqual(len(calls), 1)
            argv, kwargs = calls[0]
            self.assertEqual(argv, [str(xdg), entry.as_uri()])
            self.assertTrue(argv[1].startswith('file://'))
            self.assertIn('%20', argv[1])
            child_environment = kwargs['env']
            for key in ('LD_PRELOAD', 'LD_LIBRARY_PATH', 'LD_AUDIT', 'LD_DEBUG'):
                self.assertNotIn(key, child_environment)
            for key in ('HOME', 'DISPLAY', 'WAYLAND_DISPLAY', 'XAUTHORITY',
                        'XDG_RUNTIME_DIR', 'DBUS_SESSION_BUS_ADDRESS', 'UNCHANGED'):
                self.assertEqual(child_environment[key], environment[key])
            self.assertTrue(kwargs['start_new_session'])
            self.assertTrue(kwargs['close_fds'])
            self.assertIs(kwargs['stdin'], subprocess.DEVNULL)
            self.assertNotIn('shell', kwargs)

    def test_symlinked_entry_is_refused_without_starting_a_process(self):
        with tempfile.TemporaryDirectory(prefix='help-opener-link-') as temporary:
            parent = Path(temporary)
            root = parent / 'published docs'
            (root / 'help').mkdir(parents=True, mode=0o755)
            helper.PUBLIC_DOC_ROOT = root
            outside = parent / 'outside.html'
            outside.write_text('<html>outside</html>', encoding='utf-8')
            (root / 'help' / 'main.html').symlink_to(outside)
            spawn = Mock()
            with self.assertRaises(helper.HelpError):
                helper.open_help(environment={}, spawn=spawn)
            spawn.assert_not_called()
            self.assertEqual(outside.read_text(encoding='utf-8'), '<html>outside</html>')

    def test_missing_writable_hardlinked_or_symlinked_roots_are_refused(self):
        with tempfile.TemporaryDirectory(prefix='help-opener-bad-') as temporary:
            parent = Path(temporary)
            root, entry = self.make_tree(parent)
            spawn = Mock()
            missing = parent / 'missing'
            for bad in (missing,):
                with self.assertRaises(helper.HelpError):
                    helper.PUBLIC_DOC_ROOT = bad
                    helper.open_help(environment={}, spawn=spawn)
            entry.chmod(0o666)
            with self.assertRaises(helper.HelpError):
                helper.open_help(environment={}, spawn=spawn)
            entry.chmod(0o644)
            outside = parent / 'outside.html'
            outside.write_text('<html>outside</html>', encoding='utf-8')
            entry.unlink()
            os.link(outside, entry)
            with self.assertRaises(helper.HelpError):
                helper.open_help(environment={}, spawn=spawn)
            entry.unlink()
            entry.write_text('<html>synthetic help</html>', encoding='utf-8')
            entry.chmod(0o644)
            linked_root = parent / 'linked-help'
            linked_root.symlink_to(root, target_is_directory=True)
            helper.PUBLIC_DOC_ROOT = linked_root
            with self.assertRaises(helper.HelpError):
                helper.open_help(environment={}, spawn=spawn)
            spawn.assert_not_called()

    def test_relative_root_and_missing_xdg_open_fail_closed(self):
        with tempfile.TemporaryDirectory(prefix='help-opener-noxdg-') as temporary:
            parent = Path(temporary)
            root, _entry = self.make_tree(parent)
            spawn = Mock()
            with self.assertRaises(helper.HelpError):
                helper.PUBLIC_DOC_ROOT = Path('relative')
                helper.open_help(environment={}, spawn=spawn)
            old = helper.XDG_OPEN_CANDIDATES
            helper.XDG_OPEN_CANDIDATES = (str(parent / 'absent-xdg-open'),)
            try:
                with self.assertRaises(helper.HelpError):
                    helper.PUBLIC_DOC_ROOT = root
                    helper.open_help(environment={}, spawn=spawn)
            finally:
                helper.XDG_OPEN_CANDIDATES = old
            spawn.assert_not_called()

    def test_cli_refuses_a_missing_page_without_running_xdg_open(self):
        result = subprocess.run([sys.executable, str(ROOT / 'tools/package/help_opener.py')],
                                text=True, capture_output=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('atokx3-help-opener:', result.stderr)


if __name__ == '__main__':
    unittest.main()
