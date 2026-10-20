"""Placement stays optional and separate from content/lifetime IPC."""
from pathlib import Path
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[2]


class DetailPlacementContract(unittest.TestCase):
    def test_sources_and_default_off_gate(self):
        for name in ('src/detail/placement_policy.h', 'src/detail/placement_bus.h',
                     'src/detail/placement_bus.cpp', 'tools/probe/kwin_detail_placement.js',
                     'docs/detail-window-adjacent-trial.md'):
            self.assertTrue((ROOT / name).is_file(), name)
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        self.assertRegex(cmake, r'option\(ATOK_DETAIL_KWIN_PLACEMENT\s+"[^"]*"\s+OFF\)')
        self.assertIn('test_detail_placement.cpp', cmake)

    def test_script_is_geometry_only(self):
        file = ROOT / 'tools/probe/kwin_detail_placement.js'
        self.assertTrue(file.is_file())
        source = file.read_text()
        for forbidden in ('.caption', '.resourceClass', '.resourceName', '.pid',
                          '.internalId', 'registerShortcut(', 'registerScreenEdge(',
                          'setGeometry(', 'moveResize(', 'workspace.activeWindow =',
                          'workspace.activeClient ='):
            self.assertNotIn(forbidden, source)
        for expected in ('org.atokx3.DetailPlacement', '/Placement', 'UpdateGeometry'):
            self.assertIn(expected, source)

    def test_script_mock(self):
        self.assertTrue((ROOT / 'tools/probe/kwin_detail_placement.js').is_file())
        node = shutil.which('node') or shutil.which('nodejs')
        if not node:
            self.skipTest('Node fixture runs separately in the probe-test Docker image')
        subprocess.run([node, str(ROOT / 'tests/probe/test_kwin_detail_placement.js')],
                       cwd=ROOT, check=True, timeout=20)


if __name__ == '__main__':
    unittest.main()
