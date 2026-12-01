"""Dry-run validates the installed GUI contract without starting product code."""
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


class InstalledGtk2Launcher(unittest.TestCase):
    def test_private_endpoint_plan_and_readonly_policy(self):
        with tempfile.TemporaryDirectory(prefix='gtk2-plan-') as temporary:
            scratch = Path(temporary)
            source = ROOT / 'tools/package/installed_gui.py'
            self.assertTrue(source.is_file(), 'standalone installed launcher is missing')
            script = scratch / 'atokx3-tool.py'
            script.write_bytes(source.read_bytes())
            bridge, product = scratch / 'gtk2', scratch / 'product'
            bridge.mkdir()
            (product / 'lib/client/xaux').mkdir(parents=True)
            for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1'):
                (bridge / name).write_bytes(b'synthetic-only')
                (bridge / name).chmod(0o700)
            executable = product / 'lib/client/xaux/PropertyAux'
            executable.write_bytes(b'never-executed')
            executable.chmod(0o700)
            (scratch / 'installed-gui.json').write_text(json.dumps({
                'version': 1, 'bridge_dir': str(bridge), 'product_root': str(product)}))
            endpoint = scratch / 'aux.sock'
            authority = scratch / 'authority'
            authority.write_bytes(b'synthetic-authority')
            authority.chmod(0o600)
            environment = dict(os.environ, HOME=str(scratch), XDG_RUNTIME_DIR=str(scratch),
                               DISPLAY=':99', XAUTHORITY=str(authority),
                               LD_PRELOAD='/must/not/be/inherited.so',
                               ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE='1')
            # Avoid dynamic-loader noise in the interpreter used to launch the
            # plan. Hostile inherited shim selection is tested in --read-only.
            environment.pop('LD_PRELOAD')
            with socket.socket(socket.AF_UNIX) as listener:
                listener.bind(str(endpoint)); endpoint.chmod(0o600); listener.listen(4)
                listener.settimeout(0.05)
                stop = threading.Event()
                failures = []
                def serve_probes():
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
                service = threading.Thread(target=serve_probes)
                service.start()
                try:
                    command = [sys.executable, str(script), '--socket', str(endpoint),
                               '--owner-pid', str(os.getpid()), '--dry-run']
                    result = subprocess.run(command, env=environment, text=True, capture_output=True)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    plan = json.loads(result.stdout)
                    self.assertEqual(plan['argv'][0], str(bridge / 'propertyaux-launcher'))
                    self.assertIn(str(executable), plan['argv'])
                    self.assertEqual(plan['env']['ATOK_AUX_SOCKET'], str(endpoint))
                    self.assertEqual(plan['env']['LD_PRELOAD'], str(bridge / 'libiiimcf.so.3'))
                    self.assertEqual(plan['env']['ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE'], '1')
                    readonly = subprocess.run(command + ['--read-only'], env=environment,
                                               text=True, capture_output=True)
                    self.assertEqual(readonly.returncode, 0, readonly.stdout + readonly.stderr)
                    self.assertNotEqual(json.loads(readonly.stdout)['env'].get('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE'), '1')
                    endpoint.chmod(0o666)
                    refused = subprocess.run(command, env=environment, text=True, capture_output=True)
                    self.assertNotEqual(refused.returncode, 0)
                finally:
                    stop.set()
                    service.join(timeout=2)
                    self.assertFalse(service.is_alive(), "probe fixture thread did not stop")
                if failures:
                    raise failures[0]


if __name__ == '__main__':
    unittest.main()
