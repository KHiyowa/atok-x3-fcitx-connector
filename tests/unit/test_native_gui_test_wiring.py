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


if __name__ == '__main__':
    unittest.main()
