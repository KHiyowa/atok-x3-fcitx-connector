#!/usr/bin/env python3
"""Grouped readonly detail on an already isolated worker; no GUI automation."""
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
    parser.add_argument("--reading", default="taishou")
    parser.add_argument("--candidate", default="対象")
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
            assert response not in (102, 103, 104), ("input side effect or error", response)
            if response == 101 and sid == 1:
                state = snapshot(body)
            elif response == 105:
                assert sid == session and body == integers(0)
                return replies
            else:
                replies.append((response, body))

    def get_group():
        before = state.copy()
        replies = request(17, integers(2))
        bodies = [body for kind, body in replies if kind == 107]
        assert len(bodies) == 1
        body = bodies[0]
        schema, kind, ordinal = struct.unpack_from("!3I", body)
        title, offset = text(body, 12)
        dictionary_id, offset = text(body, offset)
        selected_body, offset = text(body, offset)
        count = struct.unpack_from("!I", body, offset)[0]
        offset += 4
        assert (schema, kind, ordinal) == (2, 1, state["ordinal"]), (
            "detail identity mismatch", schema, kind, ordinal, state["ordinal"],
            state["preedit"], state["candidates"])
        # Connector-local group bound is 16; do not confuse it with the
        # product's candidate-page limit (9).
        assert not dictionary_id and 2 <= count <= 16
        entries = []
        for _ in range(count):
            heading, offset = text(body, offset)
            note, offset = text(body, offset)
            assert heading and note
            entries.append((heading, note))
        assert offset == len(body) and (title, selected_body) in entries
        for key in ("preedit", "ordinal", "candidates", "comments", "visible", "focused"):
            assert state[key] == before[key], key
        return entries

    request(1)
    request(2, integers(1))
    for char in args.reading:
        request(3, integers(ord(char.upper()), ord(char), 0))
    for _ in range(3):
        request(3, integers(32, 32, 0))
        if state["visible"] and args.candidate in state["candidates"]:
            break
    assert state["visible"] and args.candidate in state["candidates"]
    ordinal = state["page_start"] + state["candidates"].index(args.candidate) + 1
    request(4, integers(2, ordinal))
    request(18, integers(1, ordinal))
    entries = get_group()
    request(19, integers(1, ordinal))
    assert get_group() == entries  # dictionary collection restores the whole group
    moved = False
    for heading, _ in entries:
        if heading != args.candidate and heading in state["candidates"]:
            other = state["page_start"] + state["candidates"].index(heading) + 1
            request(4, integers(2, other))
            assert get_group() == entries  # no additional ensure/End is needed
            moved = True
            break
    assert moved
    request(5)
    request(7, session=0)
    connection.close()
    print(json.dumps({"status": "pass", "group_entries": len(entries),
                      "survives_dictionary_query": True, "candidate_move": moved,
                      "no_end_key": True, "query_input_unchanged": True}))


if __name__ == "__main__":
    main()
