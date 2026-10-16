"""First launch creates only safe, private GUI state directories."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class InstalledGtk2Home(unittest.TestCase):
    def launcher(self):
        spec = importlib.util.spec_from_file_location('installed_gui_home_test', ROOT / 'tools/package/installed_gui.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module

    def test_first_launch_and_repeat_create_all_private_directories(self):
        launcher = self.launcher()
        with tempfile.TemporaryDirectory(prefix='gtk2-home-') as temporary:
            home = Path(temporary) / 'gui-home'
            launcher.prepare_private_home(home)
            launcher.prepare_private_home(home)
            for relative in ('.', '.config', '.cache', '.local', '.local/share', 'runtime'):
                directory = home / relative
                self.assertTrue(directory.is_dir(), str(directory))
                self.assertEqual(directory.stat().st_mode & 0o077, 0)

    def test_symlinked_home_refused_before_creating_children(self):
        launcher = self.launcher()
        with tempfile.TemporaryDirectory(prefix='gtk2-home-refuse-') as temporary:
            scratch = Path(temporary)
            outside = scratch / 'outside'
            outside.mkdir(mode=0o700)
            home = scratch / 'gui-home'
            home.symlink_to(outside, target_is_directory=True)
            with self.assertRaises(launcher.LauncherError):
                launcher.prepare_private_home(home)
            self.assertEqual(list(outside.iterdir()), [])

    def test_symlinked_local_refused_without_writing_outside(self):
        launcher = self.launcher()
        with tempfile.TemporaryDirectory(prefix='gtk2-home-local-') as temporary:
            scratch = Path(temporary)
            outside, home = scratch / 'outside', scratch / 'gui-home'
            outside.mkdir(mode=0o700)
            home.mkdir(mode=0o700)
            (home / '.local').symlink_to(outside, target_is_directory=True)
            with self.assertRaises(launcher.LauncherError):
                launcher.prepare_private_home(home)
            self.assertEqual(list(outside.iterdir()), [])


if __name__ == '__main__':
    unittest.main()
