"""Layer-surface implementation is independent of KWin and viewer content."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


class DetailSurfaceContract(unittest.TestCase):
    def test_viewer_does_not_call_layer_shell_qt_directly(self):
        viewer = (ROOT / 'src/detail/viewer.cpp').read_text()
        self.assertFalse('LayerShellQt::' in viewer, 'viewer still calls LayerShellQt directly')
        self.assertFalse('#include <LayerShellQt/' in viewer, 'viewer still includes LayerShellQt')
        self.assertIn('layer_shell_surface.h', viewer)

    def test_surface_does_not_own_kwin_or_content(self):
        for suffix in ('h', 'cpp'):
            path = ROOT / 'src/detail' / ('layer_shell_surface.' + suffix)
            self.assertTrue(path.is_file(), str(path))
            source = re.sub(r'/\*.*?\*/|//[^\n]*', '', path.read_text(), flags=re.DOTALL)
            for forbidden in ('placement_bus.h', 'placement_script.h', 'PlacementBus',
                              'PlacementScript', 'org.kde.KWin', 'QDBus',
                              'detail_message.h', 'FirstShowGate'):
                self.assertNotIn(forbidden, source)

    def test_boundary_contract_is_in_cmake_regression(self):
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        self.assertTrue('test_detail_surface_contract.py' in cmake,
                        'surface boundary contract is missing from CMake')


if __name__ == '__main__':
    unittest.main()
