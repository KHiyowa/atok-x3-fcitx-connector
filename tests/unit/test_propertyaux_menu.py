"""Product-free contracts for repeatable, isolated menu launches."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('propertyaux_menu', ROOT/'tools/gui/propertyaux.py')
gui = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gui)


class MenuLaunch(unittest.TestCase):
    def test_each_open_has_fresh_output_and_lock_is_released(self):
        with tempfile.TemporaryDirectory() as directory:
            session = Path(directory)
            with gui.menu_output(session) as first:
                self.assertEqual(first.parent, session/'propertyaux-menu')
                self.assertEqual(first.stat().st_mode & 0o777, 0o700)
                (first/'propertyaux.log').write_text('preserved')
                with self.assertRaises(RuntimeError):
                    with gui.menu_output(session):
                        self.fail('a duplicate GUI must not launch')
            with gui.menu_output(session) as second:
                self.assertNotEqual(first, second)
                self.assertEqual((first/'propertyaux.log').read_text(), 'preserved')

    def test_menu_output_rejects_symlink_parent(self):
        with tempfile.TemporaryDirectory() as directory:
            session = Path(directory)/'session'
            session.mkdir(mode=0o700)
            outside = Path(directory)/'outside'
            outside.mkdir()
            (session/'propertyaux-menu').symlink_to(outside, target_is_directory=True)
            with self.assertRaises(RuntimeError):
                with gui.menu_output(session):
                    self.fail('symlink output parent must be rejected')
            self.assertEqual(list(outside.iterdir()), [])

    def test_menu_output_rejects_symlink_lock(self):
        with tempfile.TemporaryDirectory() as directory:
            session = Path(directory)
            parent = session/'propertyaux-menu'
            parent.mkdir(mode=0o700)
            sentinel = session/'sentinel'
            sentinel.write_text('unchanged')
            (parent/'launch.lock').symlink_to(sentinel)
            with self.assertRaises(RuntimeError):
                with gui.menu_output(session):
                    self.fail('symlink lock must be rejected')
            self.assertEqual(sentinel.read_text(), 'unchanged')

    def test_owner_identity_is_not_just_a_pid(self):
        identity = gui.process_identity(os.getpid())
        self.assertIsNotNone(identity)
        self.assertTrue(gui.owner_alive(os.getpid(), identity))
        self.assertFalse(gui.owner_alive(os.getpid(), ('different', 'identity')))
        self.assertIsNone(gui.process_identity(2147483647))
        self.assertFalse(gui.owner_alive(2147483647, None))

    def test_interruption_stops_only_this_gui_container(self):
        process = Mock()
        process.wait.side_effect = [KeyboardInterrupt, 143]
        with patch.object(gui.subprocess, 'run') as run:
            gui.wait_gui(process, 'atok-propertyaux-menu-test')
        self.assertEqual(run.call_args.args[0], ['docker', 'stop', '--time=2', 'atok-propertyaux-menu-test'])

    def test_owner_exit_stops_only_this_gui_container(self):
        process = Mock()
        process.wait.side_effect = [subprocess.TimeoutExpired('mock-gui', 0.5), 143]
        with patch.object(gui, 'owner_alive', return_value=False), \
             patch.object(gui.subprocess, 'run') as run:
            gui.wait_gui(process, 'atok-propertyaux-menu-test', owner_pid=1234, owner_identity=('uid', 'start'))
        run.assert_called_once()
        self.assertEqual(run.call_args.args[0], ['docker', 'stop', '--time=2', 'atok-propertyaux-menu-test'])
        self.assertNotIn('fcitx5', str(run.call_args))

    def test_normal_gui_exit_does_not_stop_other_processes(self):
        process = Mock()
        process.wait.return_value = 0
        with patch.object(gui.subprocess, 'run') as run:
            gui.wait_gui(process, 'atok-propertyaux-menu-test')
        run.assert_not_called()


if __name__ == '__main__':
    unittest.main()
