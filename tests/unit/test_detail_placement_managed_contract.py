"""Managed placement must retain the independently bounded manual probe."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


class ManagedPlacementContract(unittest.TestCase):
    def test_managed_loader_is_built_with_placement(self):
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        self.assertIn('src/detail/placement_script.cpp', cmake)
        self.assertTrue((ROOT / 'src/detail/placement_script.h').is_file())

    def test_controller_owns_automatic_script_lifecycle(self):
        viewer = (ROOT / 'src/detail/viewer.cpp').read_text()
        self.assertIsNone(re.search(r'\bPlacementScript\b', viewer),
                          'viewer still owns the managed KWin script')
        controller = ROOT / 'src/detail/kwin_placement_controller.cpp'
        self.assertTrue(controller.is_file(), 'missing KWin placement controller')
        self.assertIn('PlacementScript', controller.read_text())

    def test_manual_probe_keeps_its_safety_deadline(self):
        probe = (ROOT / 'tools/probe/kwin_detail_placement.js').read_text()
        self.assertIn('var TIMEOUT_MS = 120000;', probe)
        self.assertIn('var MAX_SENDS = 1200;', probe)
        self.assertTrue((ROOT / 'tests/probe/test_kwin_detail_placement.js').is_file())


if __name__ == '__main__':
    unittest.main()
