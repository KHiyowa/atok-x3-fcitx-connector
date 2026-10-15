"""Test-only IPC observation must be byte-transparent in both directions."""
import importlib.util
from pathlib import Path
import socket
import struct
import tempfile
import threading
import unittest
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[2]


def frame(kind, payload=b''):
    return struct.pack('!5I', 16 + len(payload), 3, kind, 17, 41) + payload


def read_exact(sock, length):
    data = b''
    while len(data) < length:
        chunk = sock.recv(length - len(data))
        if not chunk:
            raise EOFError('short proxy transaction')
        data += chunk
    return data


class WorkerProxyContract(unittest.TestCase):
    def test_snapshots_are_recorded_without_a_repository_root_import(self):
        spec = importlib.util.spec_from_file_location('isolated_proxy', ROOT / 'tools/probe/dicut_test_proxy.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        payload = (struct.pack('!8I', 1, 0, 0, 0, 0, 0, 0, 1)
                   + struct.pack('!I', 1) + 'あ'.encode('utf-16-be')
                   + struct.pack('!2I', 1, 2))
        events = []
        observer = module._FrameObserver('worker_to_client', events)
        # Probes are standalone scripts; a swallowed package import must not
        # turn a valid worker snapshot into an apparent input failure.
        with patch.dict('sys.modules', {'tools': None}):
            observer.feed(frame(101, payload))
        self.assertEqual(len(events), 1, 'snapshot disappeared from the trace')
        self.assertEqual(events[0]['snapshot']['preedit'], 'あ')
        self.assertEqual(events[0]['snapshot']['feedback'], [2])

    def test_fragmented_request_and_replies_are_unchanged_with_real_commit_observation(self):
        spec = importlib.util.spec_from_file_location('dicut_test_proxy', ROOT / 'tools/probe/dicut_test_proxy.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        request = frame(3, struct.pack('!3I', 65, 97, 0))
        replies = frame(102, struct.pack('!I', 1) + 'あ'.encode('utf-16-be')) + frame(105, struct.pack('!I', 0))
        received = []
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            with socket.socket(socket.AF_UNIX) as server:
                upstream = base / 'worker.sock'
                server.bind(str(upstream)); server.listen(1); server.settimeout(5)
                def serve():
                    with server.accept()[0] as peer:
                        peer.settimeout(5)
                        received.append(read_exact(peer, len(request)))
                        for offset in range(0, len(replies), 3):
                            peer.sendall(replies[offset:offset + 3])
                        peer.shutdown(socket.SHUT_WR)
                thread = threading.Thread(target=serve, daemon=True); thread.start()
                with module.WorkerProxy(upstream, base / 'observed.sock') as proxy:
                    with socket.socket(socket.AF_UNIX) as client:
                        client.settimeout(5); client.connect(str(base / 'observed.sock'))
                        for byte in request:
                            client.sendall(bytes([byte]))
                        self.assertEqual(read_exact(client, len(replies)), replies)
                        self.assertEqual(client.recv(1), b'')
                    thread.join(5)
                    self.assertFalse(thread.is_alive())
                self.assertEqual(received, [request])
                events = proxy.events
                self.assertEqual([(e['direction'], e['type'], e['session'], e['request']) for e in events], [
                    ('client_to_worker', 3, 41, 17), ('worker_to_client', 102, 41, 17),
                    ('worker_to_client', 105, 41, 17)])
                self.assertEqual(events[1]['text'], 'あ')
                self.assertEqual(events[0]['key'], {'code': 65, 'character': 97, 'modifiers': 0})
                self.assertEqual((base / 'observed.sock').exists(), False)


if __name__ == '__main__':
    unittest.main()
