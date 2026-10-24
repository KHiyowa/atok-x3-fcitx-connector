#!/usr/bin/env python3
"""A dictionary lookup must not disable later homonym updates in the same conversion."""
import pathlib
import socket
import struct
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "tools"))
from ipc_client import integers, receive, snapshot, text

connection = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
connection.settimeout(15)
connection.connect(sys.argv[1])
request_id = 0
state = {}


def request(kind, payload=b"", session=1):
    global request_id, state
    request_id += 1
    connection.sendall(integers(16 + len(payload), 3, kind, request_id, session) + payload)
    replies = []
    while True:
        length, version, response, rid, sid = struct.unpack("!5I", receive(connection, 20))
        assert 16 <= length <= 1048576 and version == 3 and rid == request_id
        body = receive(connection, length - 16)
        assert response not in (102, 103, 104), response
        if response == 101 and sid == 1:
            state = snapshot(body)
        elif response == 105:
            assert body == integers(0)
            return replies
        else:
            replies.append((response, body))


def select(word):
    assert word in state["candidates"], state
    ordinal = state["page_start"] + state["candidates"].index(word) + 1
    request(4, integers(2, ordinal))
    return ordinal


def check_detail(word):
    replies = request(17, integers(1))
    bodies = [body for kind, body in replies if kind == 107]
    assert len(bodies) == 1
    schema, kind, ordinal = struct.unpack_from("!3I", bodies[0])
    title, _ = text(bodies[0], 12)
    assert schema == 1 and kind == 1 and ordinal == state["ordinal"] and title == word, (word, schema, kind, title)


request(1)
request(2, integers(1))
for char in "taishou":
    request(3, integers(ord(char.upper()), ord(char), 0))
request(3, integers(32, 32, 0))
request(3, integers(32, 32, 0))
ordinal = select("対象")
request(18, integers(1, ordinal))
check_detail("対象")
request(19, integers(1, ordinal))
request(20, integers(1, ordinal))
select("対照")
check_detail("対照")
request(5)
request(7, session=0)
connection.close()
print("PASS dictionary lookup preserves subsequent homonym updates without End or re-ensure")
