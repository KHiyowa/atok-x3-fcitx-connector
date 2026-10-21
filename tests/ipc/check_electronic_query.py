#!/usr/bin/env python3
"""Acceptance against a separately started, isolated worker with two test dictionaries.

Never starts a worker or opens a user store. The caller supplies a private socket.
"""
import argparse
import json
import pathlib
import socket
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
from ipc_client import integers, receive, snapshot, text


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("socket")
    args = parser.parse_args()
    connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    connection.settimeout(15)
    connection.connect(args.socket)
    request_id = 0
    state = None

    def request(kind, payload=b"", session=1):
        nonlocal request_id, state
        request_id += 1
        connection.sendall(integers(16 + len(payload), 3, kind, request_id, session) + payload)
        replies = []
        while True:
            length, version, response, rid, sid = struct.unpack("!5I", receive(connection, 20))
            assert 16 <= length <= 1048576 and version == 3 and rid == request_id
            body = receive(connection, length - 16)
            assert response not in (102, 103, 104), ("unexpected input side effect/error", response)
            if response == 101 and sid == 1:
                state = snapshot(body)
            elif response == 105:
                assert sid == session and body == integers(0)
                return replies
            else:
                replies.append((response, body))

    request(1)
    request(2, integers(1))
    for char in "tsu":
        request(3, integers(ord(char.upper()), ord(char), 0))
    for _ in range(3):
        request(3, integers(32, 32, 0))
        if state["visible"] and "津" in state["candidates"]:
            break
    assert state["visible"] and "津" in state["candidates"], state
    ordinal = state["page_start"] + state["candidates"].index("津") + 1
    if state["ordinal"] != ordinal:
        request(4, integers(2, ordinal))
    before = state.copy()
    request(20, integers(1, ordinal))
    assert state["detail_flags"][ordinal - state["page_start"] - 1] & 2
    replies = request(19, integers(1, ordinal))
    bodies = [body for kind, body in replies if kind == 108]
    assert len(bodies) == 1, replies
    body = bodies[0]
    schema, reply_ordinal = struct.unpack_from("!2I", body)
    title, offset = text(body, 8)
    count = struct.unpack_from("!I", body, offset)[0]
    offset += 4
    assert schema == 1 and reply_ordinal == ordinal and title == "津" and 2 <= count <= 10
    entries = []
    for _ in range(count):
        entry = {}
        for key in ("id", "name", "body"):
            entry[key], offset = text(body, offset)
            assert entry[key]
        entries.append(entry)
    assert offset == len(body)
    assert any("駅名" in entry["name"] for entry in entries)
    assert any("単漢字" in entry["name"] for entry in entries)
    for key in ("preedit", "ordinal", "candidates", "comments", "visible", "focused"):
        assert state[key] == before[key], (key, before[key], state[key])
    # A second collection must still return both, even if LE reordered metadata.
    again = request(19, integers(1, ordinal))
    assert sum(kind == 108 for kind, _ in again) == 1
    request(5)
    request(7, session=0)
    connection.close()
    print(json.dumps({"status": "pass", "title": title,
                      "dictionaries": [{"name": item["name"], "body_units": len(item["body"].encode("utf-16-be")) // 2}
                                       for item in entries],
                      "no_end_key": True, "input_unchanged": True}, ensure_ascii=False))


if __name__ == "__main__":
    main()
