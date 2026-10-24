"""Acceptance contract for the product-free real-compositor panel experiment."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


@unittest.skipUnless(os.environ.get("ATOK_ISOLATED_KWIN_TEST") == "1",
                     "requires private virtual KWin, never the user's desktop")
class IsolatedKWinPanelTest(unittest.TestCase):
    def test_caret_tracking_panel_handover_and_focus(self):
        root = Path(__file__).resolve().parents[2]
        with tempfile.TemporaryDirectory() as tmp:
            result = Path(tmp) / "result.json"
            subprocess.run(
                ["python3", str(root / "tools/probe/isolated_kwin_panel.py"),
                 "--output", str(result)], check=True, timeout=120)
            report = json.loads(result.read_text())
        self.assertEqual(report["schema"], 1)
        self.assertEqual(report["backend"], "virtual")
        self.assertTrue(report["private_bus"])
        self.assertTrue(report["fresh_home"])
        self.assertTrue(report["real_compositor"])
        self.assertTrue(report["production_anchor"])
        self.assertIn("kwin", report["compositor_version"].lower())
        samples = {sample["step"]: sample for sample in report["samples"]}
        for name in ("candidate", "anchor", "caret_moved", "window_moved",
                     "candidate_restored"):
            sample = samples[name]
            self.assertEqual(sample["panel_count"], 1, name)
            self.assertTrue(sample["client_active"], name)
            panel = sample["panel"]
            caret = sample["caret"]
            client = sample["client_buffer"]
            self.assertAlmostEqual(panel[0], client[0] + caret[0], delta=2, msg=name)
            self.assertAlmostEqual(panel[1], client[1] + caret[1] + caret[3],
                                   delta=2, msg=name)
        self.assertNotEqual(samples["anchor"]["panel"][:2],
                            samples["caret_moved"]["panel"][:2])
        self.assertNotEqual(samples["caret_moved"]["client_buffer"][:2],
                            samples["window_moved"]["client_buffer"][:2])
        self.assertEqual(samples["anchor"]["panel"][2:], [1, 1])
        self.assertEqual(samples["candidate_restored"]["panel"][2:], [160, 40])
        for name in ("unmapped", "disabled", "client_destroyed"):
            self.assertEqual(samples[name]["panel_count"], 0, name)
        self.assertTrue(report["teardown_clean"])


if __name__ == "__main__":
    unittest.main()
