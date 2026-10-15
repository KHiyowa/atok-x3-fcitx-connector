"""Opt-in host trial diagnostics must preserve isolation and avoid input capture."""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]


class DicUTDiagnostics(unittest.TestCase):
    def test_generated_shell_entrypoint_forwards_trace_arguments(self):
        argv = self.command(True)
        # Execute only the generated shell dispatch with a harmless substitute
        # observer. Neither Docker nor the product is started by this test.
        image = argv.index('--entrypoint=/bridge/propertyaux-launcher') + 1
        shell = argv[image + 1:]
        with tempfile.TemporaryDirectory() as temporary:
            observer = Path(temporary) / 'observer.sh'
            observer.write_text('printf "%s\\n" "$@"\n')
            shell[2] = shell[2].replace('/dicut-startup-diagnostics.sh', str(observer))
            result = subprocess.run(shell, text=True, capture_output=True, timeout=5)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(result.stdout.startswith('/usr/bin/strace\n'), result.stdout)
        self.assertIn('raw=read,write,readv,writev,recvfrom,sendto,recvmsg,sendmsg', result.stdout)

    def command(self, trace=False, env=None):
        spec = importlib.util.spec_from_file_location('dicut_diagnostics', ROOT / 'tools/gui/dicut.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        with patch.object(module, 'assets', return_value=Path('/external')):
            with patch.dict(os.environ, {'ATOK_DICUT_ALLOW_INITIAL_VIEW': '1', **(env or {})}, clear=True):
                return module.command('/tmp/opencode/atok-gui-fixture', 'dicut-test', ':0', '/authority',
                                      trace_startup=trace)

    def test_diagnostic_mode_is_explicit_metadata_only_and_isolated(self):
        argv = self.command(True)
        for setting in ('--network=none', '--read-only', '--cap-drop=ALL',
                        '--security-opt=no-new-privileges', '--user=1000:1000',
                        'ATOK_IPC_DIAG=1'):
            self.assertIn(setting, argv)
        self.assertNotIn('--privileged', argv)
        self.assertNotIn('--cap-add=SYS_PTRACE', argv)
        self.assertNotIn('ATOK_DICUT_CAPTURE_PAYLOAD=1', argv)
        self.assertTrue(any('diagnostic' in arg for arg in argv))
        self.assertTrue(any('dicut-startup-diagnostics.sh' in arg for arg in argv))
        self.assertIn('strace', ' '.join(argv))
        self.assertEqual(argv[argv.index('-o') + 1], '/dev/stderr',
                         'trace must be saved live even when no window can be closed')
        self.assertIn('raw=read,write,readv,writev,recvfrom,sendto,recvmsg,sendmsg', argv)
        for key in ('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1', 'ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1'):
            self.assertNotIn(key, argv)

    def test_plain_launch_does_not_trace_but_forwards_requested_bridge_diagnostics(self):
        argv = self.command(env={'ATOK_IPC_DIAG': '1'})
        self.assertIn('ATOK_IPC_DIAG=1', argv)
        self.assertNotIn('strace', ' '.join(argv))
        argv = self.command()
        self.assertNotIn('ATOK_IPC_DIAG=1', argv)

    def test_help_and_trial_wrapper_expose_opt_in(self):
        result = subprocess.run([sys.executable, str(ROOT / 'tools/gui/dicut.py'), '--help'],
                                text=True, capture_output=True, timeout=10)
        self.assertEqual(result.returncode, 0)
        self.assertIn('--trace-startup', result.stdout)
        text = (ROOT / 'tools/gui/start-dicut-diagnostic-trial.sh').read_text()
        self.assertIn('ATOK_DICUT_TRACE_STARTUP=1', text)
        self.assertIn('ATOK_FCITX_TRACE_LIFECYCLE=1', text)
        self.assertIn('start-dicut-screen-trial.sh', text)

    def test_window_observer_never_manipulates_focus_or_captures_screen(self):
        text = (ROOT / 'tools/gui/dicut-startup-diagnostics.sh').read_text()
        for event in ('DICUT_DIAG event=process_start', 'DICUT_DIAG event=process_exit',
                      'DICUT_DIAG event=window', 'DICUT_DIAG event=no_window'):
            self.assertIn(event, text)
        for forbidden in ('xdotool', 'xwd ', 'import -window', 'wmctrl', 'xhost '):
            self.assertNotIn(forbidden, text)


if __name__ == '__main__':
    unittest.main()
