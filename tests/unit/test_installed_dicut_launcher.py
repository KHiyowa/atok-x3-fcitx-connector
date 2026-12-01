"""Installed dictionary launch must not depend on a repository/fresh trial."""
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


class InstalledDicUTLauncher(unittest.TestCase):
    def test_dictionary_plan_and_settings_tool_isolation(self):
        with tempfile.TemporaryDirectory(prefix='installed-dicut-') as directory:
            root = Path(directory)
            root.chmod(0o700)
            script = root / 'atokx3-tool.py'
            script.write_bytes((ROOT / 'tools/package/installed_gui.py').read_bytes())
            bridge, product = root / 'bridge', root / 'product'
            bridge.mkdir()
            xaux = product / 'lib/client/xaux'
            xaux.mkdir(parents=True)
            for path in [bridge / name for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1')] + [xaux / name for name in ('PropertyAux', 'DicUTAux')]:
                path.write_bytes(b'synthetic-not-executed')
                path.chmod(0o700)
            (root / 'installed-gui.json').write_text(json.dumps({
                'version': 1, 'bridge_dir': str(bridge), 'product_root': str(product)}))
            authority = root / 'authority'
            authority.write_bytes(b'synthetic')
            authority.chmod(0o600)
            endpoint = root / 'aux.sock'
            env = dict(os.environ, HOME=str(root), XDG_RUNTIME_DIR=str(root),
                       DISPLAY=':99', XAUTHORITY=str(authority), ATOK_AUX_TOOL='hostile',
                       ATOK_DICUT_ALLOW_INITIAL_VIEW='1', ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE='1')
            env.pop('LD_PRELOAD', None)
            with socket.socket(socket.AF_UNIX) as listener:
                listener.bind(str(endpoint))
                endpoint.chmod(0o600)
                listener.listen(8)
                listener.settimeout(0.05)
                stop = threading.Event()
                failures = []
                def serve():
                    try:
                        while not stop.is_set():
                            try:
                                peer, _ = listener.accept()
                            except socket.timeout:
                                continue
                            with peer:
                                peer.settimeout(0.5)
                                while peer.recv(1024):
                                    pass
                                peer.shutdown(socket.SHUT_WR)
                    except BaseException as exc:
                        failures.append(exc)
                service = threading.Thread(target=serve)
                service.start()
                try:
                    command = [sys.executable, str(script), '--socket', str(endpoint),
                               '--owner-pid', str(os.getpid()), '--dry-run']
                    result = subprocess.run(command + ['--tool', 'dicut'], env=env,
                                            text=True, capture_output=True)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    plan = json.loads(result.stdout)
                    self.assertEqual(plan['argv'][-1], str(xaux / 'DicUTAux'))
                    self.assertEqual(plan['env']['ATOK_AUX_TOOL'], 'DicUTAux')
                    self.assertEqual(plan['env']['GTK_IM_MODULE'], 'xim')
                    self.assertEqual(plan['env']['XMODIFIERS'], '@im=fcitx')
                    self.assertEqual(plan['env']['ATOK_DICUT_ALLOW_INITIAL_VIEW'], '1')
                    self.assertNotEqual(plan['env'].get('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE'), '1')
                    self.assertNotEqual(plan['env']['HOME'], str(root))
                    self.assertTrue(plan['env']['DBUS_SESSION_BUS_ADDRESS'].endswith('/no-session-bus'))
                    readonly = subprocess.run(command + ['--tool', 'dicut', '--read-only'],
                                              env=env, text=True, capture_output=True)
                    self.assertNotEqual(readonly.returncode, 0,
                                        'DicUT protocol is not read-only; never promise a read-only dictionary GUI')
                    result = subprocess.run(command, env=env, text=True, capture_output=True)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    settings = json.loads(result.stdout)
                    self.assertEqual(settings['argv'][-1], str(xaux / 'PropertyAux'))
                    self.assertNotEqual(settings['env'].get('ATOK_AUX_TOOL'), 'DicUTAux')
                    self.assertNotEqual(settings['env'].get('ATOK_AUX_TOOL'), 'hostile')
                    self.assertNotEqual(settings['env'].get('ATOK_DICUT_ALLOW_INITIAL_VIEW'), '1')
                    (xaux / 'DicUTAux').unlink()
                    refused = subprocess.run(command + ['--tool', 'dicut'], env=env,
                                             text=True, capture_output=True)
                    self.assertNotEqual(refused.returncode, 0)
                finally:
                    stop.set()
                    service.join(timeout=2)
                    self.assertFalse(service.is_alive(), "probe fixture thread did not stop")
                if failures:
                    raise failures[0]


if __name__ == '__main__':
    unittest.main()
