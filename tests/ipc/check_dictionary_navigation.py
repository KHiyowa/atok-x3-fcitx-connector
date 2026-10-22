#!/usr/bin/env python3
"""Explicit-link traversal against a separately started fresh-store worker.

Does not start a worker or access a real user store. Product bodies stay in
memory; the printed result contains only counts and acceptance flags.
"""
import argparse
import html
import json
import pathlib
import re
import socket
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
from ipc_client import integers, receive, snapshot, text


def field(value):
    encoded = value.encode("utf-16-be")
    return integers(len(encoded) // 2) + encoded


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("socket")
    parser.add_argument("--reading", default="tsu")
    parser.add_argument("--candidate", default="津")
    parser.add_argument("--dictionary", default="駅名")
    parser.add_argument("--repeat", action="store_true", help="repeat one search before following its next link")
    args = parser.parse_args()
    connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    connection.settimeout(15)
    connection.connect(args.socket)
    request_id = 0
    state = None

    def request(kind, payload=b"", session=1, expected_error=None):
        nonlocal request_id, state
        request_id += 1
        connection.sendall(integers(16 + len(payload), 3, kind, request_id, session) + payload)
        replies = []
        error = None
        while True:
            length, version, response, rid, sid = struct.unpack("!5I", receive(connection, 20))
            assert 16 <= length <= 1048576 and version == 3 and rid == request_id
            body = receive(connection, length - 16)
            assert response not in (102, 103), "navigation caused an input side effect"
            if response == 101 and sid == 1:
                state = snapshot(body)
            elif response == 104:
                error = struct.unpack("!I", body)[0]
            elif response == 105:
                assert sid == session and error == expected_error, (error, expected_error)
                assert body == integers(expected_error or 0)
                return replies
            else:
                replies.append((response, body))

    request(1)
    request(2, integers(1))
    for char in args.reading:
        request(3, integers(ord(char.upper()), ord(char), 0))
    for _ in range(3):
        request(3, integers(32, 32, 0))
        if state["visible"] and args.candidate in state["candidates"]:
            break
    assert state["visible"]
    visited = set()
    while args.candidate not in state["candidates"]:
        assert state["ordinal"] not in visited, "requested candidate is absent"
        visited.add(state["ordinal"])
        request(4, integers(4, 0))
    ordinal = state["page_start"] + state["candidates"].index(args.candidate) + 1
    if state["ordinal"] != ordinal:
        request(4, integers(2, ordinal))
    before = state.copy()

    def unchanged():
        for key in ("preedit", "ordinal", "page_start", "candidates", "comments", "visible", "focused"):
            assert state[key] == before[key], key

    replies = request(19, integers(1, ordinal))
    bodies = [body for kind, body in replies if kind == 108]
    assert len(bodies) == 1
    body = bodies[0]
    assert struct.unpack_from("!2I", body) == (1, ordinal)
    _, offset = text(body, 8)
    count = struct.unpack_from("!I", body, offset)[0]
    offset += 4
    entries = []
    for _ in range(count):
        entry = {}
        for key in ("id", "name", "body"):
            entry[key], offset = text(body, offset)
        entries.append(entry)
    assert offset == len(body)
    source = next(entry for entry in entries if args.dictionary in entry["name"])

    def anchors(markup):
        return [html.unescape(value) for value in re.findall(r'<A href="([^"]+)">', markup)]

    steps = 0
    previous_word = None
    for step in range(3 if args.repeat else 2):
        targets = anchors(source["body"])
        assert targets, "test dictionary must contain an internal reference"
        word = previous_word if args.repeat and step == 1 else targets[0]
        previous_word = word
        result = request(21, integers(1, ordinal) + field(source["id"]) + field(word))
        bodies = [body for kind, body in result if kind == 109]
        assert len(bodies) == 1
        payload = bodies[0]
        assert struct.unpack_from("!2I", payload) == (1, ordinal)
        headword, offset = text(payload, 8)
        assert headword == word, "href must be preserved verbatim, including U+3000"
        source = {}
        for key in ("id", "name", "body"):
            source[key], offset = text(payload, offset)
            assert source[key]
        assert offset == len(payload)
        unchanged()
        steps += 1

    # A miss is a successful empty answer, not an engine error or an old body.
    result = request(21, integers(1, ordinal) + field(source["id"]) + field("ອ"))
    payload = next(body for kind, body in result if kind == 109)
    headword, offset = text(payload, 8)
    assert headword == "ອ"
    for _ in range(3):
        value, offset = text(payload, offset)
        assert value == ""
    assert offset == len(payload)
    unchanged()
    # Keep previously published links usable after a miss disables coverage in
    # both dictionaries. Do not recover by preparing/resetting the candidate.
    result = request(21, integers(1, ordinal) + field(source["id"]) + field(previous_word))
    payload = next(body for kind, body in result if kind == 109)
    recovered_headword, offset = text(payload, 8)
    assert recovered_headword == previous_word
    for _ in range(3):
        value, offset = text(payload, offset)
        assert value
    assert offset == len(payload)
    unchanged()
    result = request(21, integers(1, ordinal + 1) + field(source["id"]) + field("word"), expected_error=3)
    assert not any(kind == 109 for kind, _ in result)
    unchanged()
    # Collection restores the original candidate-driven detail after traversal.
    assert any(kind == 108 for kind, _ in request(19, integers(1, ordinal)))
    unchanged()
    request(5)
    request(7, session=0)
    connection.close()
    print(json.dumps({"status": "pass", "navigation_steps": steps, "miss": True,
                      "repeated_word": args.repeat,
                      "recovery_after_miss": True,
                      "stale_ordinal_rejected": True, "input_unchanged": True,
                      "candidate_query_after_navigation": True}))


if __name__ == "__main__":
    main()
