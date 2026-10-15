#!/usr/bin/env python3
"""Real-worker DicUT role gates; no product GUI and no dictionary mutations."""
import argparse
import pathlib
import struct
import uuid

from check_worker import worker, Client, CREATE, DESTROY, STOP, aux_request


CREATE_DICUT, DICUT_INITIAL = 12, 13


def close(client, ids):
    for sid in ids:
        client.request(DESTROY, sid)
    client.request(STOP)
    client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary', type=pathlib.Path, required=True)
    args = parser.parse_args()
    label = uuid.uuid4().hex[:12]
    with worker('dicut-disabled-' + label, worker_binary=args.worker_binary,
                allow_native_save=True) as path:
        client = Client(path)
        client.request(CREATE_DICUT, 2, expected_error=3)
        client.request(CREATE, 1)
        close(client, [1])
    with worker('dicut-enabled-' + label, worker_binary=args.worker_binary,
                allow_dicut_initial_view=True) as path:
        client = Client(path)
        client.request(CREATE, 1)
        client.request(CREATE_DICUT, 2)
        # Tool roles cannot borrow the existing PropertyAux Get or Save routes.
        property_get = aux_request([7, 0, 0xff200000, 0, 0, 0, 0])
        client.request(8, 2, property_get, expected_error=3)
        save = aux_request([5, 3, 0x04200004, 5, 1],
                           ['辞書セット１', 'ユーザー辞書', '1,synthetic.dic'])
        client.request(11, 2, save, expected_error=3)
        # Dedicated route rejects cross-tool index and unknown command shapes.
        client.request(DICUT_INITIAL, 2, property_get, expected_error=1)
        wrong_band = struct.pack('!3I4I', 5, 4, 0, 4, 0, 0x52000018, 17)
        client.request(DICUT_INITIAL, 2, wrong_band, expected_error=3)
        bad = struct.pack('!3I7I', 5, 7, 0, 7, 0, 0xdeadbeef, 0, 0, 0, 0)
        client.request(DICUT_INITIAL, 2, bad, expected_error=3)
        client.request(DICUT_INITIAL, 2, b'', expected_error=1)
        close(client, [2, 1])
    print('PASS DicUT dedicated opt-in/role/index/shape gates; PropertyAux Save not inherited')


if __name__ == '__main__':
    main()
