#!/usr/bin/env python3
"""Readonly acceptance on an already isolated worker; never starts a product."""
import json
import pathlib
import socket
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
from ipc_client import integers, receive, snapshot, text


def main():
    connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    connection.settimeout(15)
    connection.connect(sys.argv[1])
    request_id = 0
    state = None

    def request(kind, payload=b"", session=1):
        nonlocal request_id, state
        request_id += 1
        print(json.dumps({"request": request_id, "kind": kind}), flush=True)
        connection.sendall(integers(16 + len(payload), 3, kind, request_id, session) + payload)
        replies = []
        while True:
            length, version, response, rid, sid = struct.unpack("!5I", receive(connection, 20))
            assert 16 <= length <= 1048576 and version == 3 and rid == request_id
            body = receive(connection, length - 16)
            assert response not in (102, 103, 104), ("side effect or error", response, body)
            if response == 101 and sid == 1:
                state = snapshot(body)
            elif response == 105:
                assert sid == session and body == integers(0)
                return replies
            else:
                replies.append((response, body))

    request(1)
    request(2, integers(1))
    for char in "dai":
        request(3, integers(ord(char.upper()), ord(char), 0))
    for _ in range(3):
        request(3, integers(32, 32, 0))
        if state["visible"] and "代" in state["candidates"]:
            break
    assert state["visible"] and "代" in state["candidates"], state
    ordinal = state["page_start"] + state["candidates"].index("代") + 1
    request(20, integers(1, state["ordinal"]))
    if state["ordinal"] != ordinal:
        request(4, integers(2, ordinal))
    before = state.copy()
    for _ in range(2):
        request(18, integers(1, ordinal))
        replies = request(17, integers(1))
        details = [body for kind, body in replies if kind == 107]
        assert len(details) == 1
        schema, kind, actual_ordinal = struct.unpack_from("!3I", details[0])
        title, offset = text(details[0], 12)
        dictionary_id, offset = text(details[0], offset)
        body, offset = text(details[0], offset)
        assert (schema, kind, actual_ordinal, title, dictionary_id) == (1, 1, ordinal, "代", "")
        assert body and offset == len(details[0])
        replies = request(19, integers(1, ordinal))
        dictionaries = [body for kind, body in replies if kind == 108]
        assert len(dictionaries) == 1
        schema, actual_ordinal = struct.unpack_from("!2I", dictionaries[0])
        title, offset = text(dictionaries[0], 8)
        count = struct.unpack_from("!I", dictionaries[0], offset)[0]
        offset += 4
        assert (schema, actual_ordinal, title) == (1, ordinal, "代") and count > 0
        for _ in range(count):
            for _ in range(3):
                value, offset = text(dictionaries[0], offset)
                assert value
        assert offset == len(dictionaries[0])
        for key in ("preedit", "ordinal", "candidates", "comments", "visible", "focused"):
            assert state[key] == before[key], key
    request(5)
    request(7, session=0)
    connection.close()
    print(json.dumps({"status": "pass", "combined": True, "input_unchanged": True}))


if __name__ == "__main__":
    main()
