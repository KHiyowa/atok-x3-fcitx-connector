"""The new capability regression must run in the ordinary IPC suite."""
import ast
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeDicUTWiring(unittest.TestCase):
    def test_check_ipc_includes_native_dictionary_regression(self):
        makefile = (ROOT / 'Makefile').read_text()
        suite = makefile.split('check-ipc: worker', 1)[1].split('\nfcitx5:', 1)[0]
        self.assertIn('tests/ipc/check_native_dicut.py --worker-binary', suite)

    def test_container_worker_helper_has_explicit_dictionary_capability(self):
        tree = ast.parse((ROOT / 'tests/ipc/check_worker.py').read_text())
        worker = next(node for node in tree.body if isinstance(node, ast.FunctionDef) and node.name == 'worker')
        parameters = [arg.arg for arg in worker.args.args + worker.args.kwonlyargs]
        self.assertIn('native_dicut', parameters)


if __name__ == '__main__':
    unittest.main()
