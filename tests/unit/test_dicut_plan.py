"""DicUT initial-view launch policy, without executing Docker or the product."""
import importlib.util
import os
from pathlib import Path
import unittest
import subprocess
import sys
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]


class DicUTPlan(unittest.TestCase):
    def test_user_notices_do_not_claim_dictionary_writes_are_blocked(self):
        # Broad DicUT/common families may mutate the disposable store. Product
        # read-only mounts must not be described as a dictionary-write guard.
        launcher = (ROOT / 'tools/gui/start-dicut-screen-trial.sh').read_text()
        gui = (ROOT / 'tools/gui/dicut.py').read_text()
        self.assertNotIn('No dictionary writes are allowed', launcher)
        self.assertNotIn('DicUTAux is read-only and initial-view-only', gui)
        self.assertIn('build/dicut-xim-check-ready-20261015-01', launcher)
        self.assertIn('build/dicut-xim-check-ready-20261015-01', gui)

    def test_manual_cli_has_a_help_entrypoint_without_starting_a_gui(self):
        result = subprocess.run([sys.executable, str(ROOT / 'tools/gui/dicut.py'), '--help'],
                                text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stderr)
        for argument in ('session', 'display', 'xauthority'):
            self.assertIn(argument, result.stdout.lower())

    def load(self):
        spec = importlib.util.spec_from_file_location('dicut_plan', ROOT / 'tools/gui/dicut.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module

    def test_initial_view_requires_its_own_opt_in(self):
        module = self.load()
        with patch.object(module, 'assets', return_value=Path('/external')):
            with patch.dict(os.environ, {'ATOK_DICUT_ALLOW_INITIAL_VIEW': '0',
                                        'ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE': '1'}):
                with self.assertRaises((ValueError, RuntimeError)):
                    module.command('/tmp/opencode/trial', 'dicut-test', ':0', '/authority')

    def test_initial_view_is_isolated_and_does_not_inherit_save_permissions(self):
        module = self.load()
        selected = ROOT / 'build/dicut-plan-fixture/propertyaux'
        with patch.object(module, 'assets', return_value=Path('/external assets')):
            with patch.dict(os.environ, {
                'ATOK_DICUT_ALLOW_INITIAL_VIEW': '1',
                'ATOK_DICUT_BUILD_DIR': str(selected),
                'ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE': '1',
                'ATOK_PROPERTYAUX_ALLOW_KANA_SAVE': '1',
                'ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY': '1',
            }):
                argv = module.command('/tmp/opencode/trial with spaces', 'dicut-test', ':1', '/authority')
        for flag in ('--network=none', '--read-only', '--cap-drop=ALL',
                     '--security-opt=no-new-privileges', '--user=1000:1000'):
            self.assertIn(flag, argv)
        self.assertNotIn('--privileged', argv)
        self.assertIn('ATOK_DICUT_ALLOW_INITIAL_VIEW=1', argv)
        self.assertIn('ATOK_AUX_TOOL=DicUTAux', argv)
        for setting in ('LANG=C.UTF-8', 'GTK_IM_MODULE=xim',
                        'XMODIFIERS=@im=fcitx',
                        'DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dicut-no-session-bus'):
            self.assertIn(setting, argv)
        for flag in ('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1', 'ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1',
                     'ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1'):
            self.assertNotIn(flag, argv)
        mounts = [argv[i + 1] for i, value in enumerate(argv) if value == '--mount']
        self.assertTrue(any(f'source={selected},target=/bridge,readonly' == m.split('type=bind,')[-1]
                            for m in mounts))
        self.assertTrue(any('target=/opt/atokx3,readonly' in m for m in mounts))
        self.assertFalse(any('target=/home' in m or 'connector-stores' in m for m in mounts))
        self.assertTrue(any(x.startswith('--tmpfs=/var/lib/iiim/le/atokx3:') for x in argv))
        self.assertIn('exec -a jp.co.justsystem.atokx3.DicUTAux /opt/atokx3/lib/client/xaux/DicUTAux', argv[-1])
        self.assertNotIn('/xaux/PropertyAux', argv[-1])

    def test_japanese_input_uses_xim_without_exposing_session_bus_or_host_modules(self):
        module = self.load()
        with patch.object(module, 'assets', return_value=Path('/external')):
            with patch.dict(os.environ, {'ATOK_DICUT_ALLOW_INITIAL_VIEW': '1',
                                        'GTK_IM_MODULE': 'host-module',
                                        'XMODIFIERS': '@im=host',
                                        'DBUS_SESSION_BUS_ADDRESS': 'unix:path=/host/private-bus'}):
                argv = module.command('/tmp/opencode/atok-gui-fixture', 'dicut-test', ':0', '/authority')
        self.assertIn('GTK_IM_MODULE=xim', argv)
        self.assertIn('XMODIFIERS=@im=fcitx', argv)
        self.assertNotIn('GTK_IM_MODULE=host-module', argv)
        self.assertNotIn('XMODIFIERS=@im=host', argv)
        mounts = [argv[i + 1] for i, item in enumerate(argv) if item == '--mount']
        self.assertFalse(any('/run/user/' in mount or '/host/private-bus' in mount for mount in mounts))
        self.assertNotIn('--network=host', argv)

    def test_remote_display_is_rejected(self):
        module = self.load()
        with patch.object(module, 'assets', return_value=Path('/external')):
            with patch.dict(os.environ, {'ATOK_DICUT_ALLOW_INITIAL_VIEW': '1'}):
                with self.assertRaises(ValueError):
                    module.command('/tmp/opencode/trial', 'dicut-test', 'remote:0', '/authority')


if __name__ == '__main__':
    unittest.main()
