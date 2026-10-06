#!/usr/bin/env python3
"""Fresh-store diagnostic for kana outside the halfwidth character set."""
import argparse
import pathlib
import uuid
from check_worker import worker, commit_text
from ipc_client import Client, CREATE, FOCUS, STOP, SETTINGS_READ, SETTINGS_APPLY, integers

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('policy', type=pathlib.Path)
    args = parser.parse_args()
    with worker('kana-unicode-' + uuid.uuid4().hex[:10], policy=args.policy) as path:
        client = Client(path)
        try:
            client.request(CREATE, 1); client.request(FOCUS, 1, integers(1))
            client.request(SETTINGS_READ, 1, integers(1))
            client.request(SETTINGS_APPLY, 1, integers(client.settings['revision'], 1, 0, 1))
            for code, char, expected in [(70, 'ヮ', 'ゎ'), (86, 'ヰ', 'ゐ'), (93, 'ヱ', 'ゑ'),
                                        (84, 'ヵ', 'ヵ'), (192, '`', '｀'), (192, '~', '〜'),
                                        (93, 'ｰ', 'ー'), (65, 'チ', 'ち')]:
                events = client.key(1, code, ord(char), 1)
                print(repr(char), 'preedit=', repr(client.states[1]['preedit']),
                      'events=', events, flush=True)
                assert not events and client.states[1]['preedit'] == expected
                assert commit_text(client.key(1, 10, 10)) == [(1, expected)]
            print('PASS extended kana and symbols reading/LE commit', flush=True)
            client.request(STOP)
        finally:
            client.close()

if __name__ == '__main__':
    main()
