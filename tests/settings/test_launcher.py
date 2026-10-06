#!/usr/bin/env python3
"""Product-free Fcitx window launcher tests (no Qt dependency)."""
import importlib.util
import os
import pathlib
import socket
import tempfile
import unittest
from unittest import mock

ROOT = pathlib.Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('launch_fcitx', ROOT / 'tools/settings/launch_fcitx.py')
launcher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(launcher)


class LauncherTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='settings-launch-', dir='/tmp/opencode')
        self.path = pathlib.Path(self.temp.name) / 'settings.sock'
        self.socket = socket.socket(socket.AF_UNIX)
        self.socket.bind(str(self.path))
        self.path.chmod(0o600)

    def tearDown(self):
        self.socket.close()
        self.temp.cleanup()

    def test_single_window_and_reopen(self):
        fd = launcher.acquire_lock(self.path)
        try:
            with self.assertRaises(BlockingIOError):
                launcher.acquire_lock(self.path)
        finally:
            os.close(fd)
        os.close(launcher.acquire_lock(self.path))

    def test_private_paths(self):
        self.path.parent.chmod(0o755)
        with self.assertRaises(ValueError):
            launcher.acquire_lock(self.path)
        self.path.parent.chmod(0o700)
        self.path.chmod(0o666)
        with self.assertRaises(ValueError):
            launcher.acquire_lock(self.path)

    def test_symlink_lock_rejected(self):
        lock = pathlib.Path(str(self.path) + '.qt.lock')
        lock.symlink_to(self.path.parent / 'victim')
        with self.assertRaises(OSError):
            launcher.acquire_lock(self.path)
        self.assertFalse((self.path.parent / 'victim').exists())

    def test_literal_args_and_no_fcitx_context(self):
        schema = self.path.parent / 'schema with spaces;literal.json'
        with mock.patch.object(launcher.subprocess, 'run') as run:
            run.return_value.returncode = 7
            self.assertEqual(launcher.launch(schema, self.path), 7)
            args, kwargs = run.call_args
            self.assertEqual(args[0][-3:], [str(schema), '--manager-socket', str(self.path)])
            self.assertNotIn('shell', kwargs)
            self.assertEqual(kwargs['env']['QT_IM_MODULE'], 'compose')
            self.assertEqual(kwargs['env']['XMODIFIERS'], '@im=none')
        os.close(launcher.acquire_lock(self.path))


if __name__ == '__main__':
    unittest.main()
