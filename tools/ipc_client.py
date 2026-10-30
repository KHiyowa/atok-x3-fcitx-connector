"""GUI-free v1 IPC client. One outstanding request; counted UTF16BE on the wire."""
import socket
import struct
import json

CREATE, FOCUS, KEY, LOOKUP, DESTROY, STATE, STOP = range(1, 8)
CREATE_GUI, NATIVE_SAVE = 10, 11
CREATE_NATIVE_GUI = 15
GET_DETAIL, ENSURE_DETAIL, QUERY_DICTIONARIES = 17, 18, 19
QUERY_DICTIONARY_AVAILABILITY = 20
SNAPSHOT, COMMIT, FORWARD, ERROR, DONE = range(101, 106)
AUX_REPLY, DETAIL_REPLY, DICTIONARIES_REPLY = 106, 107, 108
MAX_FRAME = 1048576
VERSION = 3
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


def dictionaries(data):
    """Decode a DICTIONARIES_REPLY (schema 1) payload strictly."""
    def word(offset):
        if offset + 4 > len(data):
            raise ValueError("truncated dictionaries reply")
        return struct.unpack_from("!I", data, offset)[0], offset + 4

    schema, offset = word(0)
    ordinal, offset = word(offset)
    if schema != 1 or not 1 <= ordinal <= 65535:
        raise ValueError("invalid dictionaries header")
    title, offset = text(data, offset)
    if not title or "\0" in title:
        raise ValueError("empty dictionaries title")
    count, offset = word(offset)
    if count > 10:
        raise ValueError("too many dictionaries")
    entries, ids = [], set()
    for _ in range(count):
        values = []
        for _field in range(3):
            value, offset = text(data, offset)
            if not value or "\0" in value:
                raise ValueError("empty dictionary field")
            values.append(value)
        if values[0] in ids:
            raise ValueError("duplicate dictionary ID")
        ids.add(values[0])
        entries.append(dict(id=values[0], name=values[1], body=values[2]))
    if offset != len(data):
        raise ValueError("trailing dictionaries data")
    return dict(ordinal=ordinal, title=title, entries=entries)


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
    # Optional SNAPSHOT schema 2/3 trail: detail flags followed by a bounded
    # action batch. Schema 1 ends after comments.
    detail_flags = []
    window_actions = []
    if offset < len(data):
        if offset + 8 > len(data):
            raise ValueError('truncated snapshot schema')
        schema, flag_count = struct.unpack_from('!2I', data, offset)
        offset += 8
        if schema not in (2, 3) or flag_count != count:
            raise ValueError('invalid snapshot detail flags')
        if offset + 4 * flag_count > len(data):
            raise ValueError('truncated snapshot detail flags')
        detail_flags = list(struct.unpack_from('!' + 'I' * flag_count, data, offset))
        if any(flags & ~3 for flags in detail_flags):
            raise ValueError('unknown snapshot detail flag bits')
        offset += 4 * flag_count
        if schema == 3:
            if offset + 4 > len(data):
                raise ValueError('missing snapshot action count')
            action_count = struct.unpack_from('!I', data, offset)[0]
            offset += 4
            if action_count > 32:
                raise ValueError('too many snapshot actions')
            previous = 0
            for _ in range(action_count):
                if offset + 20 > len(data):
                    raise ValueError('truncated snapshot action')
                hi, lo, family, kind, origin = struct.unpack_from('!5I', data, offset)
                offset += 20
                sequence = (hi << 32) | lo
                selected, offset = text(data, offset)
                if (not sequence or sequence <= previous or family not in (1, 2) or
                        kind not in (1, 2, 3) or origin not in (1, 2, 3)):
                    raise ValueError('invalid snapshot action')
                if selected and (len(selected) != 12 or not selected.startswith('electronic:') or
                                 selected[-1] not in '0123456789'):
                    raise ValueError('invalid selected dictionary ID')
                window_actions.append(dict(sequence=sequence, family=family, kind=kind,
                                           origin=origin, selected_dictionary_id=selected))
                previous = sequence
    if offset != len(data):
        raise ValueError("trailing snapshot data")
    return dict(focused=focused, visible=visible, total=total, ordinal=ordinal,
                page_count=count, page_ordinal=page_ordinal, page_start=start,
                caret=caret, preedit=preedit, candidates=candidates, feedback=feedback,
                comments=comments, detail_flags=detail_flags, window_actions=window_actions)


class Client:
    def __init__(self, path, transcript=None):
        self.socket = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.socket.settimeout(15)
        self.socket.connect(str(path))
        self.request_id = 0
        self.states = {}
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
            elif response == AUX_REPLY:
                events.append((response, sid, data))
            elif response == DICTIONARIES_REPLY:
                if sid != session:
                    raise ValueError("invalid dictionaries reply session")
                events.append((response, sid, dictionaries(data)))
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
