#!/usr/bin/env python3
"""Real LE negotiation on the dedicated DicUT route, not a synthetic reply."""
import argparse
import pathlib
import struct
import uuid

from check_worker import worker, Client, CREATE, DESTROY, STOP, COMMIT, FORWARD, FOCUS, integers, convert


def payload(index, values, strings=()):
    result = struct.pack('!3I', index, len(values), len(strings))
    result += struct.pack('!' + 'I' * len(values), *values)
    for text in strings:
        encoded = text.encode('utf-16-be')
        result += struct.pack('!I', len(encoded) // 2) + encoded
    return result


def decode(data):
    index, ni, ns = struct.unpack_from('!3I', data)
    values = struct.unpack_from('!' + 'I' * ni, data, 12)
    offset = 12 + 4 * ni
    strings = []
    for _ in range(ns):
        length, = struct.unpack_from('!I', data, offset)
        offset += 4
        strings.append(data[offset:offset + 2 * length].decode('utf-16-be'))
        offset += 2 * length
    assert offset == len(data)
    return index, values, strings


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary', type=pathlib.Path, required=True)
    args = parser.parse_args()
    label = 'dicut-negotiate-' + uuid.uuid4().hex[:12]
    with worker(label, worker_binary=args.worker_binary, allow_dicut_initial_view=True) as path:
        client = Client(path)
        try:
            client.request(CREATE, 1)
            client.request(12, 2)
            for seq in (17, 18):
                # Version and capability are supplied by the real client family.
                query = payload(5, [7, 0, 0xff200000, seq, 0, 0x11006, 1])
                client.request(13, 1, query, expected_error=3)
                events = client.request(13, 2, query)
                assert not any(kind in (COMMIT, FORWARD) for kind, _, _ in events)
                replies = [data for kind, sid, data in events if kind == 106 and sid == 2]
                assert len(replies) == 1, events
                index, values, strings = decode(replies[0])
                assert index == 5 and len(values) == 7 and len(strings) == 2
                assert values[:5] == (7, 2, 0xff300000, seq, 0), values
                assert values[5] > 0
                assert strings[1] == 'probe', strings
            for index in (0, 3, 4, 6):
                client.request(13, 2, payload(index, [7, 0, 0xff200000, 19, 0, 0x11006, 1]),
                               expected_error=1)
            # Broad GET-family forwarding can include mutations. Both routes
            # therefore need the same empty-input barrier, not just SETVALUES.
            client.request(FOCUS, 1, integers(1))
            convert(client, 1, 'kanji')
            query = payload(5, [7, 0, 0xff200000, 20, 0, 0x11006, 1])
            client.request(13, 2, query, expected_error=3)
            client.request(14, 2, payload(5, [4, 0, 0xff000000, 21]), expected_error=3)
            client.key(1, 27, 0xff1b)
            events = client.request(13, 2, query)
            assert any(kind == 106 and sid == 2 for kind, sid, _ in events)
            client.request(DESTROY, 2)
            client.request(DESTROY, 1)
            client.request(STOP)
        finally:
            client.close()
    print('PASS real-LE DicUT Negotiate/reply identity/sequence and role/index isolation')


if __name__ == '__main__':
    main()
