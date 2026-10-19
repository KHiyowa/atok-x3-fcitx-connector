"""Do not turn an unobserved GUI exit or an unsupported restart into success."""
from pathlib import Path
import unittest
import ast

ROOT = Path(__file__).resolve().parents[2]


class InstalledDicUTRunnerReview(unittest.TestCase):
    def source(self):
        return (ROOT / 'tools/probe/run_installed_dicut.py').read_text()

    def test_window_disappearance_is_not_exit_status(self):
        self.assertTrue("summary['gui_exit_status'] = 0 if exited" not in self.source(),
                        'window disappearance cannot fabricate product process exit status 0')

    def test_restart_does_not_require_unrequested_auto_recovery(self):
        self.assertTrue('the Engine must restart it' not in self.source(),
                        'persistence test must deliberately restart Fcitx/worker; automatic recovery on worker death is not supported or requested')

    def test_bootstrap_never_removes_a_fixed_worker_socket(self):
        tree = ast.parse(self.source())
        bootstrap = next(node for node in tree.body
                         if isinstance(node, ast.FunctionDef) and node.name == 'bootstrap_script')
        script = next(node.value.value for node in ast.walk(bootstrap)
                      if isinstance(node, ast.Return) and isinstance(node.value, ast.Constant))
        # The native supervisor creates an unpredictable per-generation 0700
        # directory and removes only its own pinned socket inode, so the test
        # supervisor must not unlink any socket path at all: no blind release,
        # no manual cleanup workaround, and never a live socket.
        self.assertNotIn('/run/atok/atokx3/worker.sock', script,
                         'test supervisor must not touch a fixed worker socket path')
        self.assertFalse(any('rm' in line and '.sock' in line for line in script.splitlines()),
                         'test supervisor must not remove any socket path to work around a stale socket')


if __name__ == '__main__':
    unittest.main()
