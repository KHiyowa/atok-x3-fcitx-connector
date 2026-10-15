"""Repeatable DicUT menu launches and owner-bound container cleanup."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import Mock, patch


ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('dicut_menu', ROOT / 'tools/gui/dicut.py')
gui = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gui)


class DicUTMenu(unittest.TestCase):
    def test_fcitx_wrapper_provides_the_menu_launch_configuration(self):
        wrapper = (ROOT / 'tools/gui/fcitx.sh').read_text()
        for setting in ('ATOK_DICUT_LAUNCHER=', 'ATOK_DICUT_SESSION=', 'ATOK_DICUT_PYTHON='):
            self.assertIn(setting, wrapper)

    def test_repeatable_opens_preserve_logs_and_block_duplicate_launches(self):
        with tempfile.TemporaryDirectory() as directory:
            session = Path(directory)
            with gui.menu_output(session) as first:
                self.assertEqual(first.parent, session / 'dicut-menu')
                self.assertEqual(first.stat().st_mode & 0o777, 0o700)
                (first / 'dicut.log').write_text('preserved')
                with self.assertRaises(RuntimeError):
                    with gui.menu_output(session):
                        self.fail('duplicate GUI must not launch')
            with gui.menu_output(session) as second:
                self.assertNotEqual(first, second)
                self.assertEqual((first / 'dicut.log').read_text(), 'preserved')

    def test_output_directory_and_lock_cannot_be_symlinks(self):
        with tempfile.TemporaryDirectory() as directory:
            session = Path(directory)
            outside = session / 'outside'
            outside.mkdir()
            (session / 'dicut-menu').symlink_to(outside, target_is_directory=True)
            with self.assertRaises(RuntimeError):
                with gui.menu_output(session):
                    self.fail('symlink directory')
            (session / 'dicut-menu').unlink()
            (session / 'dicut-menu').mkdir(mode=0o700)
            sentinel = outside / 'sentinel'
            sentinel.write_text('unchanged')
            (session / 'dicut-menu/launch.lock').symlink_to(sentinel)
            with self.assertRaises(RuntimeError):
                with gui.menu_output(session):
                    self.fail('symlink lock')
            self.assertEqual(sentinel.read_text(), 'unchanged')

    def test_owner_identity_and_exit_cleanup_are_tool_local(self):
        identity = gui.process_identity(os.getpid())
        self.assertTrue(gui.owner_alive(os.getpid(), identity))
        self.assertFalse(gui.owner_alive(os.getpid(), ('wrong', 'identity')))
        process = Mock()
        process.wait.side_effect = [subprocess.TimeoutExpired('GUI', 0.5), 143]
        with patch.object(gui, 'owner_alive', return_value=False), patch.object(gui.subprocess, 'run') as run:
            gui.wait_gui(process, 'atok-dicut-test', owner_pid=123, owner_identity=('uid', 'start'))
        self.assertEqual(run.call_args.args[0], ['docker', 'stop', '--time=2', 'atok-dicut-test'])
        self.assertNotIn('fcitx5', str(run.call_args))

    def test_interrupt_stops_only_its_own_gui_container(self):
        process = Mock()
        process.wait.side_effect = [KeyboardInterrupt, 143]
        with patch.object(gui.subprocess, 'run') as run:
            gui.wait_gui(process, 'atok-dicut-interrupted')
        self.assertEqual(run.call_args.args[0], ['docker', 'stop', '--time=2', 'atok-dicut-interrupted'])


if __name__ == '__main__':
    unittest.main()
