"""GUI-free v1 IPC client. One outstanding request; counted UTF16BE on the wire."""
import socket
import struct
import json
import os
import pathlib
import stat

CREATE, FOCUS, KEY, LOOKUP, DESTROY, STATE, STOP = range(1, 8)
SNAPSHOT, COMMIT, FORWARD, ERROR, DONE = range(101, 106)
MAX_FRAME = 1048576
VERSION = 3
SETTINGS_READ, SETTINGS_APPLY, SETTINGS_SNAPSHOT = 8, 9, 106


def settings_snapshot(data):
    if len(data) < 8:
        raise ValueError('short settings snapshot')
    revision, count = struct.unpack_from('!2I', data)
    if not revision or not 1 <= count <= 64:
        raise ValueError('invalid settings snapshot')
    items, offset = [], 8
    for i in range(count):
        section, offset = text(data, offset)
        key, offset = text(data, offset)
        value, offset = text(data, offset)
        choices = struct.unpack_from('!I', data, offset)[0]; offset += 4
        if not 1 <= choices <= 6:
            raise ValueError('invalid choice count')
        enum = []
        for _ in range(choices):
            number = struct.unpack_from('!i', data, offset)[0]; offset += 4
            label, offset = text(data, offset)
            enum.append(dict(value=number, label=label))
        items.append(dict(index=i, section=section, key=key, value=value, enum=enum))
    if offset != len(data):
        raise ValueError('trailing settings data')
    return dict(revision=revision, items=items)


def integers(*values):
    return struct.pack("!" + "I" * len(values), *values)


def receive(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise EOFError("worker closed the connection")
        data.extend(chunk)
    return bytes(data)


def text(data, offset=0):
    if offset + 4 > len(data):
        raise ValueError("missing text length")
    units = struct.unpack_from("!I", data, offset)[0]
    end = offset + 4 + 2 * units
    if units > 32768 or end > len(data):
        raise ValueError("invalid text length")
    return data[offset + 4:end].decode("utf-16-be"), end


def snapshot(data):
    if len(data) < 36:
        raise ValueError("short snapshot")
    fields = struct.unpack_from("!8I", data)
    focused, visible, total, ordinal, count, page_ordinal, start, caret = fields
    if focused > 1 or visible > 1 or count > 9 or total > 65535:
        raise ValueError("invalid snapshot")
    preedit, offset = text(data, 32)
    candidates = []
    for _ in range(count):
        candidate, offset = text(data, offset)
        candidates.append(candidate)
    if offset + 4 > len(data):
        raise ValueError("missing feedback count")
    feedback_count = struct.unpack_from("!I", data, offset)[0]
    offset += 4
    if feedback_count != len(preedit.encode("utf-16-be")) // 2 or offset + 4 * feedback_count > len(data):
        raise ValueError("invalid feedback length")
    feedback = list(struct.unpack_from("!" + "I" * feedback_count, data, offset))
    if any(flags > 3 for flags in feedback):
        raise ValueError("invalid feedback flags")
    offset += 4 * feedback_count
    comments = []
    for _ in range(count):
        comment, offset = text(data, offset)
        comments.append(comment)
    if offset != len(data):
        raise ValueError("trailing snapshot data")
    return dict(focused=focused, visible=visible, total=total, ordinal=ordinal,
                page_count=count, page_ordinal=page_ordinal, page_start=start,
                caret=caret, preedit=preedit, candidates=candidates, feedback=feedback, comments=comments)


class Client:
    def __init__(self, path, transcript=None, secure=False):
        if secure:
            path = pathlib.Path(path)
            parent, target = path.parent.lstat(), path.lstat()
            if (not path.is_absolute() or not stat.S_ISDIR(parent.st_mode) or
                    not stat.S_ISSOCK(target.st_mode) or parent.st_uid != os.getuid() or
                    target.st_uid != os.getuid() or parent.st_mode & 0o77 or target.st_mode & 0o77):
                raise ValueError('same-UID socket in a private directory required')
        self.socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.socket.settimeout(15)
        self.socket.connect(str(path))
        if secure:
            _, uid, _ = struct.unpack('3i', self.socket.getsockopt(socket.SOL_SOCKET, socket.SO_PEERCRED, 12))
            if uid != os.getuid():
                self.socket.close()
                raise ValueError('wrong peer UID')
        self.request_id = 0
        self.states = {}
        self.settings = None
        self.transcript = transcript

    def record(self, **entry):
        if self.transcript is not None:
            self.transcript.write(json.dumps(entry, ensure_ascii=False) + "\n")
            self.transcript.flush()

    def close(self):
        self.socket.close()

    def request(self, kind, session=0, payload=b"", *, expected_error=0, fragmented=False):
        if len(payload) > MAX_FRAME - 16:
            raise ValueError("request too large")
        self.request_id += 1
        self.record(direction="request", type=kind, request=self.request_id,
                    session=session, payload_hex=payload.hex())
        frame = integers(16 + len(payload), VERSION, kind, self.request_id, session) + payload
        if fragmented:
            for byte in frame:
                self.socket.sendall(bytes([byte]))
        else:
            self.socket.sendall(frame)
        events = []
        errors = []
        while True:
            length, version, response, request_id, sid = struct.unpack("!5I", receive(self.socket, 20))
            if not 16 <= length <= MAX_FRAME or version != VERSION or request_id != self.request_id:
                raise ValueError("invalid reply header")
            data = receive(self.socket, length - 16)
            self.record(direction="reply", type=response, request=request_id,
                        session=sid, payload_hex=data.hex())
            if response == SNAPSHOT:
                self.states[sid] = snapshot(data)
                self.record(state=self.states[sid], session=sid)
            elif response == SETTINGS_SNAPSHOT:
                if sid != session or kind not in (SETTINGS_READ, SETTINGS_APPLY):
                    raise ValueError('unexpected settings reply')
                self.settings = settings_snapshot(data)
                self.record(settings=self.settings, session=sid)
            elif response == COMMIT:
                value, end = text(data)
                if end != len(data):
                    raise ValueError("trailing commit data")
                events.append((response, sid, value))
                self.record(commit=value, session=sid)
            elif response == FORWARD:
                if len(data) != 12:
                    raise ValueError("invalid forwarded key")
                events.append((response, sid, struct.unpack("!3I", data)))
            elif response == ERROR:
                if len(data) != 4 or sid != session:
                    raise ValueError("invalid error")
                errors.append(struct.unpack("!I", data)[0])
            elif response == DONE:
                if len(data) != 4 or sid != session:
                    raise ValueError("invalid completion")
                code = struct.unpack("!I", data)[0]
                if code != expected_error or errors != ([code] if code else []):
                    raise AssertionError((kind, session, code, errors, expected_error))
                if not code and kind == DESTROY:
                    self.states.pop(session, None)
                return events
            else:
                raise ValueError("unknown response")

    def key(self, session, code, character=0, modifiers=0):
        return self.request(KEY, session, integers(code, character, modifiers))

    def type(self, session, word):
        for char in word:
            if not "a" <= char <= "z":
                raise ValueError("type() supports lower-case romaji only")
            self.key(session, ord(char.upper()), ord(char))


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("socket")
    parser.add_argument("--word", default="kanji")
    args = parser.parse_args()
    client = Client(args.socket)
    try:
        client.request(CREATE, 1)
        client.request(FOCUS, 1, integers(1))
        client.type(1, args.word)
        client.key(1, 32, 32)
        client.key(1, 32, 32)
        print(client.states[1])
        print(client.key(1, 10, 10))
        client.request(DESTROY, 1)
        client.request(STOP)
    finally:
        client.close()
