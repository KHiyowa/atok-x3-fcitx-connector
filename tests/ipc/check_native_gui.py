#!/usr/bin/env python3
"""Installed native-store PropertyAux settings role over the real 32bit LE.

The only data directory is the explicit private native store (`--native-store
... --native-gui`); no fresh tmpfs attestation is involved. Legacy GUI/DicUT
roles, normal sessions, and the kana Save alias must stay refused, and the
native Save/Finish must run behind its own opt-in.
"""
import argparse
import pathlib
import uuid

from check_worker import worker, aux_request, Client, CREATE, DESTROY, STOP
from check_kana_save import response
from check_dicset_compat import get

CREATE_GUI, CREATE_DICUT, NATIVE_SAVE = 10, 12, 11
CREATE_NATIVE_GUI = 15
SECTION, MODE = '入力・変換', '漢字入力モード'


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
    scratch = pathlib.Path('/tmp/opencode') / f'native-gui-{label}'
    scratch.mkdir(parents=True, exist_ok=True)
    store = scratch / 'store'
    store.mkdir(mode=0o700)

    # The Save opt-in alone, without the explicit launcher args, cannot create
    # the role. A fresh tmpfs worker still serves the *fresh* GUI role, so only
    # the native role request is expected to fail here.
    with worker('native-gui-envonly-' + label, allow_native_save=True,
                worker_binary=args.worker_binary) as path:
        client = Client(path)
        client.request(CREATE_NATIVE_GUI, 2, expected_error=3)
        close(client, [])

    # A pinned native store without the `--native-gui` capability stays closed.
    with worker('native-gui-storeonly-' + label, store=store, native_store=True,
                allow_native_save=True, worker_binary=args.worker_binary) as path:
        client = Client(path)
        client.request(CREATE_NATIVE_GUI, 2, expected_error=3)
        client.request(CREATE_GUI, 2, expected_error=3)
        client.request(CREATE_DICUT, 2, expected_error=3)
        close(client, [])

    # Creation is available with the explicit launcher, but Save still needs its
    # own opt-in environment.
    with worker('native-gui-noSave-' + label, store=store, native_gui=True,
                worker_binary=args.worker_binary) as path:
        client = Client(path)
        client.request(CREATE, 1)
        client.request(CREATE_NATIVE_GUI, 2)
        client.request(NATIVE_SAVE, 1, aux_request([4, 0, 0x0420000a, 0]), expected_error=3)
        client.request(NATIVE_SAVE, 2, aux_request([4, 0, 0x0420000a, 0]), expected_error=3)
        close(client, [2, 1])

    # Full installed capability: legacy roles refused, native role Save + mode Get.
    save = aux_request([5, 5, 0x04200004, 30, 2],
                       [SECTION, MODE, 'カナ漢', 'connector-native-fixture', 'arbitrary-value'])
    finish = aux_request([4, 0, 0x0420000a, 0])
    with worker('native-gui-role-' + label, store=store, native_gui=True,
                allow_native_save=True, worker_binary=args.worker_binary) as path:
        client = Client(path)
        client.request(CREATE, 1)
        client.request(CREATE_GUI, 3, expected_error=3)
        client.request(CREATE_DICUT, 3, expected_error=3)
        client.request(CREATE_NATIVE_GUI, 2)
        response(client.request(NATIVE_SAVE, 2, save), 2, 0x04200004, 30)
        response(client.request(NATIVE_SAVE, 2, finish), 2, 0x0420000a, 0)
        _, texts = get(client, 2, [5, 3, 0x04200003, 1, 2], [SECTION, MODE, 'connector-native-fixture'])
        assert texts == [SECTION, MODE, 'カナ漢', 'connector-native-fixture', 'arbitrary-value'], texts
        close(client, [2, 1])
    print('PASS native-store settings role: explicit launcher gate, legacy/normal refusal, '
          'opt-in native Save/Finish and real-LE readback')


if __name__ == '__main__':
    main()
