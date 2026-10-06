#!/usr/bin/env python3
"""Real worker settings round trip, restarted fresh store, negative guards."""
import argparse
import pathlib
import uuid
from check_worker import worker, assets
from ipc_client import Client, CREATE, FOCUS, STOP, SETTINGS_READ, SETTINGS_APPLY, integers


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('policy', type=pathlib.Path)
    args = p.parse_args()
    tag = 'settings-' + uuid.uuid4().hex[:12]
    store = assets() / 'connector-stores' / tag
    assert not store.exists()

    def connect(label):
        return worker(tag + '-' + label, policy=args.policy, store=store)

    with connect('apply') as path:
        c = Client(path)
        try:
            c.request(CREATE, 1); c.request(FOCUS, 1, integers(1))
            c.request(SETTINGS_READ, 1, integers(1))
            original = c.settings['items'][0]['value']
            choices = c.settings['items'][0]['enum']
            old = next(x['value'] for x in choices if x['label'] == original)
            new = next(x for x in choices if x['label'] != original)
            rev = c.settings['revision']
            c.request(SETTINGS_APPLY, 1, integers(rev, 1, 999, 1), expected_error=1)
            c.request(SETTINGS_APPLY, 1, integers(rev, 1, 0, 99), expected_error=1)
            c.request(SETTINGS_APPLY, 1, integers(rev+1, 1, 0, 1), expected_error=6)
            c.request(SETTINGS_APPLY, 1, integers(rev, 1, 0, new['value'] & 0xffffffff))
            assert c.settings['items'][0]['value'] == new['label']
            c.request(SETTINGS_APPLY, 1, integers(rev, 1, 0, old), expected_error=6)
            c.request(STOP)
        finally:
            c.close()
    with connect('restart-restore') as path:
        c = Client(path)
        try:
            c.request(CREATE, 1); c.request(FOCUS, 1, integers(1))
            c.request(SETTINGS_READ, 1, integers(1))
            assert c.settings['items'][0]['value'] == new['label']
            c.request(SETTINGS_APPLY, 1, integers(c.settings['revision'], 1, 0, old))
            assert c.settings['items'][0]['value'] == original
            c.request(STOP)
        finally:
            c.close()
    with connect('restored') as path:
        c = Client(path)
        try:
            c.request(CREATE, 1); c.request(SETTINGS_READ, 1, integers(1))
            assert c.settings['items'][0]['value'] == original
            c.request(STOP)
        finally:
            c.close()
    print(f'PASS worker apply/restart/restore/restart; validation guards; store={store}')


if __name__ == '__main__':
    main()
