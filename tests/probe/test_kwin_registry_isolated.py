"""Run only inside the product-free, private-bus KWin probe container."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


@unittest.skipUnless(os.environ.get("ATOK_ISOLATED_KWIN_TEST") == "1",
                     "requires isolated KWin container; never use desktop sockets")
class IsolatedKWinRegistryTest(unittest.TestCase):
    def test_dedicated_inputmethod_connection_and_normal_client_differ(self):
        root = Path(__file__).resolve().parents[2]
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "result.json"
            subprocess.run(
                ["python3", str(root / "tools/probe/isolated_kwin_registry.py"),
                 "--output", str(output)],
                check=True, timeout=90)
            report = json.loads(output.read_text())
        self.assertEqual(report["schema"], 1)
        self.assertEqual(report["backend"], "virtual")
        self.assertIn("kwin", report["compositor_version"].lower())
        self.assertTrue(report["private_bus"])
        self.assertTrue(report["fresh_home"])
        self.assertTrue(report["normal"]["wl_compositor"])
        self.assertTrue(report["privileged"]["wl_compositor"])
        for interface in ("zwp_input_panel_v1", "zwp_input_method_v1"):
            self.assertFalse(report["normal"][interface])
            self.assertTrue(report["privileged"][interface])
        # This is a KWin v1-path probe, not evidence of v2 popup support.
        self.assertFalse(report["normal"]["zwp_input_method_manager_v2"])
        self.assertFalse(report["privileged"]["zwp_input_method_manager_v2"])


if __name__ == "__main__":
    unittest.main()
