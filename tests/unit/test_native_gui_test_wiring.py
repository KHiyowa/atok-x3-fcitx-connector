"""The standard IPC suite must exercise the installed settings capability."""
from pathlib import Path
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeGuiTestWiring(unittest.TestCase):
    def test_installer_suite_discovers_all_installed_gtk2_regressions(self):
        runner = (ROOT / 'tools/docker/check-installer-tests.sh').read_text()
        self.assertIn('unittest discover -s tests/unit -p', runner)
        self.assertIn('test_installed_gtk2*.py', runner)

    def test_standard_ipc_suite_runs_native_gui_regression(self):
        result = subprocess.run(['make', '-n', 'check-ipc'], cwd=ROOT,
                                text=True, capture_output=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('python3 tests/ipc/check_native_gui.py --worker-binary build/worker/atok-worker', result.stdout)

    def test_installed_help_action_is_covered_by_the_native_regression(self):
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        source = (ROOT / 'tests/fcitx5/test_client.cpp').read_text()
        engine = (ROOT / 'src/fcitx5/engine.cpp').read_text()
        self.assertIn('fcitx_installed_help_menu', cmake)
        self.assertIn('fcitx_installed_help_menu_missing', cmake)
        self.assertIn('installedHelpMenuActivationTest', source)
        self.assertIn('helpAction_', engine)
        self.assertIn('ATOK Help menu unavailable: configured opener is missing or unsafe', engine)
        self.assertIn('ATOK Help menu unavailable: action registration failed', engine)
        self.assertGreaterEqual(engine.count('statusArea().addAction(fcitx::StatusGroup::InputMethod,helpAction_.get())'), 2)
        self.assertLess(engine.index('propertyAuxAction_.get()); ic->updateUserInterface'),
                        engine.index('dicutAction_.get()); ic->updateUserInterface'))
        self.assertLess(engine.index('dicutAction_.get()); ic->updateUserInterface'),
                        engine.index('helpAction_.get()); ic->updateUserInterface'))


if __name__ == '__main__':
    unittest.main()
