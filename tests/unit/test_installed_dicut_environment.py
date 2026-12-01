"""Installed launcher tool selection: allowlist, executable check and env scrub."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading
import unittest

ROOT = Path(__file__).resolve().parents[2]


class InstalledDicUTEnvironment(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix='installed-dicut-env-')
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.root.chmod(0o700)
        self.script = self.root / 'atokx3-tool.py'
        self.script.write_bytes((ROOT / 'tools/package/installed_gui.py').read_bytes())
        self.bridge = self.root / 'bridge'
        self.product = self.root / 'product'
        self.bridge.mkdir()
        self.xaux = self.product / 'lib/client/xaux'
        self.xaux.mkdir(parents=True)
        for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1'):
            path = self.bridge / name
            path.write_bytes(b'synthetic-not-executed')
            path.chmod(0o700)
        for name in ('PropertyAux', 'DicUTAux'):
            path = self.xaux / name
            path.write_bytes(b'synthetic-not-executed')
            path.chmod(0o700)
        (self.root / 'installed-gui.json').write_text(json.dumps({
            'version': 1, 'bridge_dir': str(self.bridge), 'product_root': str(self.product)}))
        authority = self.root / 'authority'
        authority.write_bytes(b'synthetic')
        authority.chmod(0o600)
        self.environment = dict(os.environ, HOME=str(self.root), XDG_RUNTIME_DIR=str(self.root),
                                DISPLAY=':99', XAUTHORITY=str(authority),
                                ATOK_AUX_TOOL='hostile', ATOK_DICUT_ALLOW_INITIAL_VIEW='1',
                                ATOK_DICUT_SESSION='inherited-session',
                                ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE='1')
        self.environment.pop('LD_PRELOAD', None)

    def plan(self, *extra):
        endpoint = self.root / f'aux-{len(list(self.root.glob("aux-*")))}.sock'
        with socket.socket(socket.AF_UNIX) as listener:
            listener.bind(str(endpoint))
            endpoint.chmod(0o600)
            listener.listen(4)
            listener.settimeout(0.05)
            stop = threading.Event()
            failures = []
            def serve():
                while not stop.is_set():
                    try:
                        peer, _ = listener.accept()
                    except socket.timeout:
                        continue
                    try:
                        with peer:
                            peer.settimeout(0.5)
                            while peer.recv(1024):
                                pass
                            peer.shutdown(socket.SHUT_WR)
                    except BaseException as exc:
                        failures.append(exc)
                        return
            service = threading.Thread(target=serve)
            service.start()
            try:
                command = [sys.executable, str(self.script), '--socket', str(endpoint),
                           '--owner-pid', str(os.getpid()), '--dry-run', *extra]
                result = subprocess.run(command, env=self.environment, text=True, capture_output=True)
            finally:
                stop.set()
                service.join(timeout=2)
                self.assertFalse(service.is_alive(), "probe fixture thread did not stop")
            if failures:
                raise failures[0]
        return result

    def test_dicut_read_only_is_refused(self):
        result = self.plan('--tool', 'dicut', '--read-only')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('not a read-only', result.stderr)

    def test_check_validates_selected_executable_before_inspection(self):
        dicut = self.xaux / 'DicUTAux'
        dicut.unlink()
        dicut.symlink_to(self.xaux / 'PropertyAux')
        result = self.plan('--tool', 'dicut', '--check')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('real file', result.stderr)
        dicut.unlink()
        dicut.write_bytes(b'synthetic-not-executed')
        dicut.chmod(0o600)
        result = self.plan('--tool', 'dicut', '--check')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('executable', result.stderr)

    def test_unknown_tool_name_is_never_a_path(self):
        result = self.plan('--tool', str(self.xaux / 'PropertyAux'))
        self.assertNotEqual(result.returncode, 0)
        self.assertNotIn(str(self.xaux / 'PropertyAux'), result.stdout)

    def test_inherited_dicut_and_tool_identity_are_scrubbed(self):
        result = self.plan('--tool', 'dicut')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        environment = json.loads(result.stdout)['env']
        self.assertEqual(environment['ATOK_DICUT_ALLOW_INITIAL_VIEW'], '1')
        self.assertNotIn('ATOK_DICUT_SESSION', environment)
        self.assertNotEqual(environment.get('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE'), '1')
        result = self.plan()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        environment = json.loads(result.stdout)['env']
        self.assertEqual(environment.get('ATOK_AUX_TOOL'), None)
        self.assertEqual(environment.get('ATOK_DICUT_ALLOW_INITIAL_VIEW'), None)
        self.assertEqual(environment.get('ATOK_DICUT_SESSION'), None)

    def test_old_settings_layout_still_reads_without_dicut_asset(self):
        (self.xaux / 'DicUTAux').unlink()
        result = self.plan()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(json.loads(result.stdout)['argv'][-1], str(self.xaux / 'PropertyAux'))
        result = self.plan('--tool', 'dicut')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('DicUTAux', result.stderr)

    def test_dicut_asset_must_be_executable(self):
        (self.xaux / 'DicUTAux').chmod(0o600)
        result = self.plan('--tool', 'dicut')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('executable', result.stderr)


if __name__ == '__main__':
    unittest.main()
