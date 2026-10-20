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

    def test_expired_worker_wait_must_not_remove_live_socket(self):
        tree = ast.parse(self.source())
        bootstrap = next(node for node in tree.body
                         if isinstance(node, ast.FunctionDef) and node.name == 'bootstrap_script')
        script = next(node.value.value for node in ast.walk(bootstrap)
                      if isinstance(node, ast.Return) and isinstance(node.value, ast.Constant))
        removal = script.index('rm -f /run/atok/atokx3/worker.sock')
        self.assertTrue('test "$busy" -eq 0 ||' in script[:removal],
                        'bounded worker wait exhaustion must fail closed before stale proxy socket removal')


if __name__ == '__main__':
    unittest.main()
