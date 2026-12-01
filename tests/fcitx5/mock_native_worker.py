#!/usr/bin/env python3
"""Delayed native-startup peer; no product assets or real user data."""
import os
import pathlib
import signal
import socket
import struct
import time
import sys

CREATE, FOCUS, KEY, AUX_GET, STATE = 1, 2, 3, 8, 6
AUX_REPLY, DONE, SNAPSHOT, COMMIT = 106, 105, 101, 102


def integers(*values):
    return b"".join(struct.pack("!I", value) for value in values)


def receive(sock, count):
    result = bytearray()
    while len(result) < count:
        part = sock.recv(count - len(result))
        if not part:
            raise EOFError
        result.extend(part)
    return bytes(result)


def text(value):
    data = value.encode("utf-16-be")
    return integers(len(data) // 2) + data


def aux_mode_reply():
    data = integers(4, 7, 3, 7, 3, 0x04300003, 1, 1, 0, 1)
    return data + text("入力・変換") + text("漢字入力モード") + text("Ｒ漢")


def aux_character_type_reply():
    data = integers(4, 7, 3, 7, 3, 0x04300003, 1, 1, 0, 1)
    return data + text("入力・変換") + text("入力文字種") + text("ひらがな")


def aux_candidate_key_reply(token):
    data = integers(4, 7, 3, 7, 3, 0x04300003, token, 1, 0, 1)
    return data + text("入力・変換") + text("候補選択キー") + text("数字")


def aux_get_payload(key):
    return integers(4, 5, 2, 5, 2, 0x04200003, 1, 1) + text("入力・変換") + text(key)


def aux_candidate_key_payload():
    return integers(4, 5, 2, 5, 2, 0x04200003, 30, 1) + text("入力・変換") + text("候補選択キー")


path = pathlib.Path(sys.argv[2])
time.sleep(0.15)  # Exercise bounded startup buffering before the socket exists.
listener = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
listener.bind(str(path))
path.chmod(0o600)
listener.listen(1)
peer, _ = listener.accept()
try:
    while True:
        try:
            length, version, kind, request, session = struct.unpack("!5I", receive(peer, 20))
        except EOFError:
            break
        payload = receive(peer, length - 16)
        def send(reply_kind, data):
            peer.sendall(integers(16 + len(data), version, reply_kind, request, session) + data)
        if kind == AUX_GET:
            # Explicit default readbacks for only the two known read-only
            # properties; reject unexpected queries instead of masking them.
            if payload == aux_get_payload("漢字入力モード"):
                send(AUX_REPLY, aux_mode_reply())
            elif payload == aux_get_payload("入力文字種"):
                send(AUX_REPLY, aux_character_type_reply())
            elif payload == aux_candidate_key_payload():
                send(AUX_REPLY, aux_candidate_key_reply(30))
            else:
                raise ValueError("unexpected AUX_GET payload")
        elif kind == KEY:
            code, char, modifiers = struct.unpack("!3I", payload)
            assert modifiers == 0
            keys_path = pathlib.Path(os.environ.get(
                "ATOK_TEST_MOCK_KEYS_PATH", str(path.with_suffix(".keys"))))
            with keys_path.open("a") as stream:
                stream.write(chr(char))
            send(COMMIT, text(chr(char)))
        elif kind not in (CREATE, FOCUS, STATE):
            raise ValueError("unexpected current worker request type %d" % kind)
        send(DONE, integers(0))
        # Opt-in supervised-exit fixture: let the Engine observe a real EOF
        # after a completed reply, either as a normal exit code or a signal.
        action = os.environ.get("ATOK_TEST_MOCK_EXIT")
        if kind == KEY and action:
            peer.close()
            listener.close()
            path.unlink(missing_ok=True)
            delay = int(os.environ.get("ATOK_TEST_MOCK_EXIT_DELAY_MS", "0")) / 1000
            if delay:
                time.sleep(delay)
            if action == "signal":
                os.kill(os.getpid(), signal.SIGTERM)
                time.sleep(1)
            elif action == "hang":
                # Reclamation fixture: the peer connection is gone, but the
                # process survives SIGTERM, so a supervisor that stops the
                # worker synchronously blocks until it escalates to SIGKILL.
                signal.signal(signal.SIGTERM, signal.SIG_IGN)
                time.sleep(30)
            else:
                sys.exit(int(action))
finally:
    peer.close()
    listener.close()
    path.unlink(missing_ok=True)
