import os
import pathlib
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / 'tools/gui/start-private-trial.sh'


class PrivateGuiTrialTests(unittest.TestCase):
    def test_launcher_fails_closed_before_touching_existing_fcitx_or_display(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            bin_dir = tmp / 'bin'
            bin_dir.mkdir()
            marker = tmp / 'commands-called'
            # Any attempted setup/control command records an observable side effect.
            for name in ('pgrep', 'fcitx5', 'dbus-run-session', 'docker', 'mktemp', 'mkdir'):
                fake = bin_dir / name
                fake.write_text(f'#!/bin/sh\necho {name} >> "{marker}"\nexit 0\n')
                fake.chmod(0o755)
            private_home = tmp / 'home' / 'investigation'
            private_home.mkdir(parents=True)
            sentinel = private_home / 'user-data'
            sentinel.write_text('preserve')
            env = dict(os.environ, PATH=f'{bin_dir}:/usr/bin:/bin',
                       HOME=str(tmp / 'home'), ATOK_EXTERNAL_DIR=str(private_home),
                       DISPLAY=':0', WAYLAND_DISPLAY='wayland-0',
                       XDG_RUNTIME_DIR=str(tmp))
            result = subprocess.run(['sh', str(SCRIPT)], env=env, text=True,
                                    capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('UNSUPPORTED', result.stderr)
            self.assertFalse(marker.exists(), 'must not probe/control daemons, bus, display, Docker, or create trial paths')
            self.assertEqual(sentinel.read_text(), 'preserve')

    def test_direct_fcitx_entrypoint_is_not_present(self):
        self.assertFalse((ROOT / 'tools/gui/private-fcitx.sh').exists())

    def test_disabled_headless_launcher_remains_separate_from_desktop_runner(self):
        desktop_runner = ROOT / 'tools/gui/start-desktop-private-trial.sh'
        self.assertTrue(desktop_runner.is_file())
        self.assertIn('UNSUPPORTED', SCRIPT.read_text())
        self.assertNotEqual(SCRIPT, desktop_runner)


if __name__ == '__main__':
    unittest.main()
