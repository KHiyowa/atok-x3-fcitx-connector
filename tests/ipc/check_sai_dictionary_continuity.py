#!/usr/bin/env python3
"""Readonly dictionary regression for isolated real-LE 'sai' candidate traversal.

The caller starts a worker with read-only product mounts and a fresh private
store. No GUI automation or user store access; no dictionary text is logged.
"""
import argparse
import json
import pathlib
import socket
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
from ipc_client import dictionaries, integers, receive, snapshot


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("socket")
    parser.add_argument("--only-marked", action="store_true")
    args = parser.parse_args()
    connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    connection.settimeout(20)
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
            assert response not in (102, 103, 104), ("unexpected output/error", kind, response)
            if response == 101 and sid == 1:
                state = snapshot(body)
            elif response == 105:
                assert sid == session and body == integers(0), (kind, request_id)
                return replies
            else:
                replies.append((response, body))

    request(1)
    request(2, integers(1))
    for char in "sai":
        request(3, integers(ord(char.upper()), ord(char), 0))
    request(3, integers(32, 32, 0))
    request(3, integers(32, 32, 0))
    assert state["visible"] and state["page_start"] == 0
    request(4, integers(2, 1))
    visited = set()
    marked = unmarked = later_page = target_count = 0
    for _ in range(256):
        ordinal = state["ordinal"]
        if ordinal in visited:
            break
        visited.add(ordinal)
        request(20, integers(1, ordinal))
        index = ordinal - state["page_start"] - 1
        flags = state["detail_flags"][index]
        target = state["candidates"][index] == "齋"
        if flags & 1:
            request(18, integers(1, ordinal))
        request(17, integers(2))
        if flags & 2 or not args.only_marked:
            before = state.copy()
            replies = request(19, integers(1, ordinal))
            results = [dictionaries(body) for kind, body in replies if kind == 108]
            assert len(results) == 1, ("missing dictionary reply", ordinal)
            result = results[0]
            assert result["ordinal"] == ordinal
            assert result["title"] == before["candidates"][index]
            assert bool(result["entries"]) == bool(flags & 2), ("marker/body mismatch", ordinal)
            for key in ("preedit", "ordinal", "candidates", "comments", "visible", "focused"):
                assert state[key] == before[key], ("query changed input", key, ordinal)
            if flags & 2:
                marked += 1
                later_page += before["page_start"] > 0
            else:
                unmarked += 1
            if target:
                assert before["page_start"] > 0 and result["entries"]
                target_count += 1
        request(4, integers(4, 0))
    else:
        raise AssertionError("candidate traversal did not wrap")
    assert marked and later_page and target_count == 1
    assert len(visited) > 18 and (args.only_marked or unmarked)
    request(5)
    request(7, session=0)
    connection.close()
    print(json.dumps({"status": "pass", "visited": len(visited),
                      "marked_with_body": marked, "unmarked_empty": unmarked,
                      "later_page_bodies": later_page, "sai_variant_body": True,
                      "query_input_unchanged": True, "no_end_key": True}))


if __name__ == "__main__":
    main()
