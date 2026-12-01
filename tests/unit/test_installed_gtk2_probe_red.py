"""A readiness connection must be retired before the real GUI connects."""
import importlib.util
import os
from pathlib import Path
import socket
import struct
import tempfile
import threading
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "installed_gui_probe_test", ROOT / "tools/package/installed_gui.py")
GUI = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(GUI)


class InstalledGtk2Probe(unittest.TestCase):
    def test_probe_waits_for_service_to_retire_connection(self):
        with tempfile.TemporaryDirectory(prefix="gtk2-probe-") as temporary:
            endpoint = Path(temporary) / "aux.sock"
            retired = threading.Event()
            failures = []
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
                listener.bind(str(endpoint))
                endpoint.chmod(0o600)
                listener.listen(1)
                listener.settimeout(0.1)

                def service():
                    try:
                        peer, _ = listener.accept()
                        with peer:
                            peer.settimeout(3)
                            self.assertEqual(peer.recv(1), b"", "probe must send no AUX frame")
                            time.sleep(0.15)
                            retired.set()
                    except BaseException as exc:
                        failures.append(exc)

                thread = threading.Thread(target=service)
                thread.start()
                try:
                    GUI.validate_endpoint(endpoint, os.getpid())
                    retired_before_return = retired.is_set()
                finally:
                    thread.join(timeout=4)
                self.assertFalse(thread.is_alive(), "probe fixture must terminate")
                if failures:
                    raise failures[0]
                self.assertTrue(retired_before_return,
                                "launcher must await probe retirement before spawning the GUI")

    def test_unexpected_probe_payload_fails_closed(self):
        with tempfile.TemporaryDirectory(prefix="gtk2-probe-data-") as temporary:
            endpoint = Path(temporary) / "aux.sock"
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
                listener.bind(str(endpoint)); endpoint.chmod(0o600); listener.listen(1)
                listener.settimeout(0.1)
                failures = []

                def serve():
                    try:
                        peer, _ = listener.accept()
                        with peer:
                            peer.settimeout(2)
                            peer.recv(1)
                            peer.sendall(b"x")
                    except BaseException as exc:
                        failures.append(exc)

                thread = threading.Thread(target=serve)
                thread.start()
                try:
                    with self.assertRaises(GUI.LauncherError):
                        GUI.validate_endpoint(endpoint, os.getpid())
                finally:
                    thread.join(timeout=3)
                self.assertFalse(thread.is_alive())
                if failures:
                    raise failures[0]

    def test_probe_ack_timeout_fails_closed(self):
        with tempfile.TemporaryDirectory(prefix="gtk2-probe-timeout-") as temporary:
            endpoint = Path(temporary) / "aux.sock"
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
                listener.bind(str(endpoint)); endpoint.chmod(0o600); listener.listen(1)
                listener.settimeout(0.1)
                failures = []

                def serve():
                    try:
                        peer, _ = listener.accept()
                        with peer:
                            peer.settimeout(2)
                            peer.recv(1)
                            time.sleep(2.2)
                    except BaseException as exc:
                        failures.append(exc)

                thread = threading.Thread(target=serve)
                thread.start()
                started = time.monotonic()
                try:
                    with self.assertRaises(GUI.LauncherError):
                        GUI.validate_endpoint(endpoint, os.getpid())
                    self.assertLess(time.monotonic() - started, 2.8)
                finally:
                    thread.join(timeout=3)
                self.assertFalse(thread.is_alive())
                if failures:
                    raise failures[0]

    def test_duplicate_launch_lock_rejects_before_probe(self):
        with tempfile.TemporaryDirectory(prefix="gtk2-probe-lock-") as temporary:
            root = Path(temporary)
            endpoint = root / "aux.sock"
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
                listener.bind(str(endpoint)); endpoint.chmod(0o600); listener.listen(1)
                identity = GUI.validate_owner(os.getpid())
                with GUI.LaunchLock(root, {"pid": os.getpid()}):
                    with mock.patch.object(GUI, "script_directory", return_value=root), \
                         mock.patch.object(GUI, "load_layout", return_value={
                             "bridge_dir": root, "product_root": root}), \
                         mock.patch.object(GUI, "require_directory"), \
                         mock.patch.object(GUI, "require_installed_file"), \
                         mock.patch.object(GUI, "validate_owner", return_value=identity), \
                         mock.patch.object(GUI, "build_environment", return_value={
                             "ATOK_AUX_SOCKET": str(endpoint), "HOME": str(root)}), \
                         mock.patch.object(GUI, "build_argv", return_value=[]), \
                         mock.patch.object(GUI, "missing_dependencies", return_value=[]), \
                         mock.patch.object(GUI, "validate_endpoint") as probe, \
                         mock.patch("sys.argv", ["atokx3-tool.py", "--socket", str(endpoint),
                                                 "--owner-pid", str(os.getpid())]):
                        self.assertEqual(GUI.main(), 1)
                        probe.assert_not_called()

    def test_peer_owner_pid_mismatch_closes_without_fin_wait(self):
        self.assert_bad_credentials(pid=os.getpid() + 1, uid=os.getuid(),
                                    message="--owner-pid")

    def test_peer_uid_mismatch_closes_without_fin_wait(self):
        self.assert_bad_credentials(pid=os.getpid(), uid=os.getuid() + 1,
                                    message="same UID")

    def assert_bad_credentials(self, pid, uid, message):
        with tempfile.TemporaryDirectory(prefix="gtk2-probe-credential-") as temporary:
            endpoint = Path(temporary) / "aux.sock"
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
                listener.bind(str(endpoint)); endpoint.chmod(0o600); listener.listen(1)

                class FakeProbe:
                    closed = False
                    shutdown_called = False

                    def settimeout(self, _timeout):
                        pass

                    def connect(self, _path):
                        pass

                    def getsockopt(self, *_args):
                        return struct.pack("3i", pid, uid, os.getgid())

                    def shutdown(self, _how):
                        self.shutdown_called = True

                    def close(self):
                        self.closed = True

                probe = FakeProbe()
                with mock.patch.object(GUI.socket, "socket", return_value=probe):
                    with self.assertRaisesRegex(GUI.LauncherError, message):
                        GUI.validate_endpoint(endpoint, os.getpid())
                self.assertTrue(probe.closed, "credential rejection must close the probe fd")
                self.assertFalse(probe.shutdown_called, "rejected credentials must not enter EOF wait")


if __name__ == "__main__":
    unittest.main()
