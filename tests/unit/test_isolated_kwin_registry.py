"""Offline safety checks; these tests must not start a compositor."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[2]
RUNNER = ROOT / "tools/probe/isolated_kwin_registry.py"


class IsolatedKWinSafetyTest(unittest.TestCase):
    def test_panel_runner_has_same_opt_in_and_no_overwrite_guards(self):
        runner = ROOT / "tools/probe/isolated_kwin_panel.py"
        env = os.environ.copy()
        env.pop("ATOK_ISOLATED_KWIN_TEST", None)
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "result.json"
            result = subprocess.run(
                ["python3", str(runner), "--output", str(output)], env=env,
                capture_output=True, text=True, timeout=5)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("refusing", result.stderr)
            self.assertFalse(output.exists())
            output.write_text("prior evidence\n")
            env["ATOK_ISOLATED_KWIN_TEST"] = "1"
            result = subprocess.run(
                ["python3", str(runner), "--output", str(output)], env=env,
                capture_output=True, text=True, timeout=5)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(output.read_text(), "prior evidence\n")

    def test_teardown_signals_descendants_even_if_leader_already_exited(self):
        spec = importlib.util.spec_from_file_location("isolated_kwin", RUNNER)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        child = mock.Mock(pid=12345)
        child.poll.return_value = 0
        with mock.patch.object(module.os, "killpg") as killpg:
            module.teardown([child], None)
        killpg.assert_any_call(12345, module.signal.SIGTERM)

    def test_requires_explicit_isolated_opt_in(self):
        env = os.environ.copy()
        env.pop("ATOK_ISOLATED_KWIN_TEST", None)
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "report.json"
            result = subprocess.run(
                ["python3", str(RUNNER), "--output", str(output)],
                env=env, capture_output=True, text=True, timeout=5)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("refusing", result.stderr)
            self.assertFalse(output.exists())

    def test_existing_report_and_symlink_are_never_overwritten(self):
        env = os.environ.copy()
        env["ATOK_ISOLATED_KWIN_TEST"] = "1"
        with tempfile.TemporaryDirectory() as tmp:
            original = Path(tmp) / "original"
            original.write_text("existing evidence\n")
            link = Path(tmp) / "link"
            link.symlink_to(original)
            for output in (original, link):
                result = subprocess.run(
                    ["python3", str(RUNNER), "--output", str(output)],
                    env=env, capture_output=True, text=True, timeout=5)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(original.read_text(), "existing evidence\n")
            self.assertTrue(link.is_symlink())

    def test_registry_matching_is_exact_and_outputs_only_fixed_names(self):
        spec = importlib.util.spec_from_file_location("isolated_kwin", RUNNER)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        observed = module.registry(
            "interface: 'wl_compositor', version: 6, name: 1\n"
            "interface: 'zwp_input_panel_v1', version: 1, name: 2\n"
            "interface: 'zwp_input_method_v1_suffix', version: 1, name: 3\n"
            "SECRET title arbitrary zwp_input_method_manager_v2\n")
        self.assertTrue(observed["wl_compositor"])
        self.assertTrue(observed["zwp_input_panel_v1"])
        self.assertFalse(observed["zwp_input_method_v1"])
        self.assertFalse(observed["zwp_input_method_manager_v2"])
        self.assertEqual(set(observed), set(module.INTERFACES))


if __name__ == "__main__":
    unittest.main()
