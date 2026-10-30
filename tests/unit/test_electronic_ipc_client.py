import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("electronic_ipc_client", Path(__file__).resolve().parents[2] / "tools/ipc_client.py")
ipc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ipc)


class FakeSocket:
    def __init__(self, incoming):
        self.incoming = incoming

    def settimeout(self, _):
        pass

    def connect(self, _):
        pass

    def sendall(self, _):
        pass

    def recv(self, size):
        result, self.incoming = self.incoming[:size], self.incoming[size:]
        return result


class ElectronicClientTest(unittest.TestCase):
    @staticmethod
    def snapshot_payload(schema, actions=()):
        def text(value):
            body = value.encode("utf-16-be")
            return ipc.integers(len(body) // 2) + body
        payload = ipc.integers(1, 0, 0, 0, 0, 0, 0, 0) + text("") + ipc.integers(0)
        payload += ipc.integers(schema, 0)
        if schema == 3:
            payload += ipc.integers(len(actions))
            for sequence, family, kind, origin, selected in actions:
                payload += ipc.integers(sequence >> 32, sequence & 0xffffffff,
                                        family, kind, origin) + text(selected)
        return payload

    def test_snapshot_schema_three_window_action(self):
        decoded = ipc.snapshot(self.snapshot_payload(3, [(7, 2, 1, 1, "electronic:1")]))
        self.assertEqual(decoded["window_actions"], [dict(sequence=7, family=2, kind=1,
                                                           origin=1, selected_dictionary_id="electronic:1")])

    def test_snapshot_legacy_schema_has_no_actions(self):
        self.assertEqual(ipc.snapshot(self.snapshot_payload(2))["window_actions"], [])

    def test_snapshot_schema_three_rejects_duplicate_sequence(self):
        with self.assertRaises(ValueError):
            ipc.snapshot(self.snapshot_payload(3, [(7, 2, 1, 1, ""), (7, 2, 2, 1, "")]))

    def test_dictionary_response_is_routed_through_client_request(self):
        def text(value):
            body = value.encode("utf-16-be")
            return ipc.integers(len(body) // 2) + body

        payload = ipc.integers(1, 1) + text("word") + ipc.integers(1)
        payload += text("electronic:0") + text("Dictionary") + text("body")
        frames = ipc.integers(16 + len(payload), 3, 108, 1, 1) + payload
        frames += ipc.integers(20, 3, 105, 1, 1, 0)
        with patch.object(ipc.socket, "socket", return_value=FakeSocket(frames)):
            client = ipc.Client("unused-private-test-socket")
            events = client.request(19, 1, ipc.integers(1, 1))
        self.assertEqual(events, [(108, 1, ipc.dictionaries(payload))])


if __name__ == "__main__":
    unittest.main()
