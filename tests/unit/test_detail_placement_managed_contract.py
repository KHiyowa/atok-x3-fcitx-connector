"""Managed placement must retain the independently bounded manual probe."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class ManagedPlacementContract(unittest.TestCase):
    def test_managed_loader_is_built_with_placement(self):
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        self.assertIn('src/detail/placement_script.cpp', cmake)
        self.assertTrue((ROOT / 'src/detail/placement_script.h').is_file())

    def test_viewer_owns_automatic_script_lifecycle(self):
        viewer = (ROOT / 'src/detail/viewer.cpp').read_text()
        self.assertIn('PlacementScript', viewer)
        self.assertIn('placementScript_', viewer)

    def test_manual_probe_keeps_its_safety_deadline(self):
        probe = (ROOT / 'tools/probe/kwin_detail_placement.js').read_text()
        self.assertIn('var TIMEOUT_MS = 120000;', probe)
        self.assertIn('var MAX_SENDS = 1200;', probe)
        self.assertTrue((ROOT / 'tests/probe/test_kwin_detail_placement.js').is_file())


if __name__ == '__main__':
    unittest.main()
