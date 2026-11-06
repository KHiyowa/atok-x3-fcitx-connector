"""KWin acquisition must not own surface mapping or content lifetime."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


class DetailControllerContract(unittest.TestCase):
    def test_viewer_uses_results_not_kwin_implementation(self):
        viewer = re.sub(r'/\*.*?\*/|//[^\n]*', '',
                        (ROOT / 'src/detail/viewer.cpp').read_text(), flags=re.DOTALL)
        for forbidden in ('PlacementBus', 'PlacementScript', 'acceptedRevision()',
                          'firstShowPlacementRevision_', 'firstShowBoundarySet_',
                          'QScreen::geometryChanged', 'QScreen::availableGeometryChanged',
                          'QGuiApplication::screens()', 'placementController_->snapshot()',
                          'tracePlacement(', 'lastPlacementTrace_',
                          'placement_policy.h', 'placement_bus.h', 'placement_script.h'):
            found = (re.search(r'\b' + forbidden + r'\b', viewer)
                     if forbidden in {'PlacementBus', 'PlacementScript'} else forbidden in viewer)
            self.assertFalse(found, 'viewer still owns ' + forbidden)
        self.assertTrue('kwin_placement_controller.h' in viewer)
        self.assertTrue('FirstShowGate' in viewer)
        self.assertIsNotNone(re.search(r'firstShowTimeoutMs_\s*=\s*1000\b', viewer),
                             'viewer must retain the 1000ms first-show deadline')

    def test_controller_never_operates_a_surface(self):
        for suffix in ('h', 'cpp'):
            path = ROOT / 'src/detail' / ('kwin_placement_controller.' + suffix)
            self.assertTrue(path.is_file(), str(path))
            source = re.sub(r'/\*.*?\*/|//[^\n]*', '', path.read_text(), flags=re.DOTALL)
            for forbidden in ('LayerShellQt', 'layer_shell_surface.h', 'QWindow', 'QWidget',
                              'FirstShowGate', 'activateWindow(', 'requestUpdate(',
                              '->show(', '->hide(', '->raise(', '.show(', '.hide(', '.raise('):
                self.assertFalse(forbidden in source, 'controller must not depend on ' + forbidden)

    def test_controller_regressions_are_registered(self):
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        for name in ('test_detail_placement_decision.cpp',
                     'test_detail_placement_controller.cpp',
                     'test_detail_controller_contract.py'):
            self.assertTrue(name in cmake, 'missing CMake regression: ' + name)

    def test_private_bus_runner_is_found_before_registering_controller_test(self):
        cmake = (ROOT / 'CMakeLists.txt').read_text()
        discovery = re.search(r'find_program\(\s*ATOK_DBUS_RUN_SESSION\b', cmake)
        registration = re.search(r'add_test\(\s*NAME\s+detail_placement_controller\b', cmake)
        self.assertIsNotNone(discovery)
        self.assertIsNotNone(registration)
        self.assertLess(discovery.start(), registration.start(),
                        'fresh CMake configure must register the private-bus controller test')

    def test_first_show_does_not_recompute_placement_readiness(self):
        viewer = re.sub(r'/\*.*?\*/|//[^\n]*', '',
                        (ROOT / 'src/detail/viewer.cpp').read_text(), flags=re.DOTALL)
        self.assertIsNone(re.search(r'placementController_->placementReady\s*\(', viewer),
                          'first-show readiness must reuse the applied placement decision')

    def test_geometry_notifications_do_not_reconnect_screen_signals(self):
        controller = (ROOT / 'src/detail/kwin_placement_controller.cpp').read_text()
        for signal in ('geometryChanged', 'availableGeometryChanged'):
            connection = re.search(
                r'connect\(screen,\s*&QScreen::' + signal + r'\b.*?\}\)',
                controller, re.DOTALL)
            self.assertIsNotNone(connection, signal + ' notification must remain connected')
            self.assertNotIn('attachScreenSignals()', connection.group(),
                             signal + ' must recompute placement without reconnecting')


if __name__ == '__main__':
    unittest.main()
