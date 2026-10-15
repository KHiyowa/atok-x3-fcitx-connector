#!/usr/bin/env python3
"""Narrow kana-mode save/readback against fresh, isolated real LE stores."""
import argparse
import pathlib
import struct
import tempfile
import uuid

from check_worker import worker, aux_request, Client, CREATE, FOCUS, DESTROY, STOP, COMMIT, assets, integers

AUX_GET, AUX_SAVE = 8, 9
SECTION, KEY = '入力・変換', '漢字入力モード'


def response(events, sid, command, token):
    replies = [value for kind, owner, value in events if kind == 106 and owner == sid]
    assert len(replies) == 1, 'one real LE AUX reply required'
    data = replies[0]
    index, ni, ns = struct.unpack_from('!3I', data)
    assert index == 4 and ni in (6, 7)
    values = struct.unpack_from('!' + 'I'*ni, data, 12)
    assert values[:6] == (ni, ns, command + 0x100000, token, 1, 0), values
    offset = 12 + ni*4
    texts = []
    for _ in range(ns):
        units, = struct.unpack_from('!I', data, offset)
        offset += 4
        texts.append(data[offset:offset + 2*units].decode('utf-16-be'))
        offset += 2*units
    assert offset == len(data)
    return values, texts


def read_mode(client, sid):
    command, token = 0x04200003, 11
    events = client.request(AUX_GET, sid, aux_request([5, 2, command, token, 1], [SECTION, KEY]))
    values, texts = response(events, sid, command, token)
    assert values[6] == 1 and len(texts) == 3 and texts[:2] == [SECTION, KEY]
    assert texts[2] in ('Ｒ漢', 'カナ漢')
    return texts[2]


def save_payload(value, key=KEY):
    return aux_request([5, 3, 0x04200004, 17, 1], [SECTION, key, value])


def finish_payload():
    return aux_request([4, 0, 0x0420000a, 0])


def save_and_finish(client, value):
    response(client.request(AUX_SAVE, 2, save_payload(value)), 2, 0x04200004, 17)
    client.request(AUX_SAVE, 1, finish_payload(), expected_error=3)
    noop = aux_request([5, 1, 0x04200004, 31, 0], ['synthetic-noop-section'])
    response(client.request(AUX_SAVE, 2, noop), 2, 0x04200004, 31)
    response(client.request(AUX_SAVE, 2, finish_payload()), 2, 0x0420000a, 0)
    client.request(AUX_SAVE, 2, finish_payload(), expected_error=3)
    assert read_mode(client, 2) == value
    assert read_mode(client, 1) == value


def close_worker(client):
    client.request(DESTROY, 2)
    client.request(DESTROY, 1)
    client.request(STOP)
    client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary', type=pathlib.Path)
    args = parser.parse_args()
    run = uuid.uuid4().hex[:12]
    stores = assets()/'connector-stores'
    stores.mkdir(exist_ok=True)
    store = pathlib.Path(tempfile.mkdtemp(prefix='kana-save-'+run+'-', dir=stores))
    with worker('kana-denied-'+run, worker_binary=args.worker_binary) as path:
        client = Client(path)
        client.request(CREATE, 1)
        client.request(CREATE, 2)
        client.request(AUX_SAVE, 2, save_payload('カナ漢'), expected_error=3)
        assert read_mode(client, 2) == 'Ｒ漢'
        close_worker(client)
    print('PASS default read-only worker refuses kana save')
    with worker('kana-save-'+run, store=store, allow_kana_save=True, worker_binary=args.worker_binary) as path:
        client = Client(path)
        client.request(CREATE, 1)
        client.request(CREATE, 2)
        client.request(FOCUS, 1, integers(1))
        assert read_mode(client, 2) == 'Ｒ漢'
        client.request(AUX_SAVE, 2, save_payload('unknown'), expected_error=1)
        client.request(AUX_SAVE, 2, save_payload('カナ漢', 'other-setting'), expected_error=1)
        client.type(1, 'a')
        client.request(AUX_SAVE, 2, save_payload('カナ漢'), expected_error=3)
        client.key(1, 27, 0xff1b)
        save_and_finish(client, 'カナ漢')
        # JIS kana A is halfwidth TI on the wire and actual LE commits hiragana TI.
        client.key(1, 65, 0xff81)
        events = client.key(1, 10, 10)
        assert [(sid, value) for kind, sid, value in events if kind == COMMIT] == [(1, 'ち')]
        close_worker(client)
    print('PASS real LE Save/Finish/readback and separate input context kana commit')
    with worker('kana-restart-'+run, store=store, allow_kana_save=True, worker_binary=args.worker_binary) as path:
        client = Client(path)
        client.request(CREATE, 1)
        client.request(CREATE, 2)
        assert read_mode(client, 2) == 'カナ漢'
        save_and_finish(client, 'Ｒ漢')
        close_worker(client)
    print('PASS new worker reads saved kana mode; test-only store restored to roman')


if __name__ == '__main__':
    main()
