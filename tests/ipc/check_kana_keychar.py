#!/usr/bin/env python3
"""Isolated diagnostic: ASCII versus halfwidth-kana keyChar in kana input mode.

No IIIMF source/table is imported or copied; these are a few standard JIS kana
positions and Unicode characters, sent through the existing worker protocol.
This does not enable kana mapping in the Fcitx connector.
"""
import argparse
import pathlib
import uuid
from check_worker import worker, commit_text
from ipc_client import Client, CREATE, FOCUS, STOP, SETTINGS_READ, SETTINGS_APPLY, integers


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('policy', type=pathlib.Path)
    args = parser.parse_args()
    tag = 'kana-keychar-' + uuid.uuid4().hex[:12]
    # No named store: all writes are to a new tmpfs, discarded on worker exit.
    with worker(tag, policy=args.policy) as path:
        client = Client(path)
        try:
            client.request(CREATE, 1)
            client.request(FOCUS, 1, integers(1))
            client.request(SETTINGS_READ, 1, integers(1))
            item = next(x for x in client.settings['items']
                        if x['section'] == '入力・変換' and x['key'] == '漢字入力モード')
            index, original = item['index'], item['value']
            assert original == 'Ｒ漢', original
            choices = {x['label']: x['value'] for x in item['enum']}

            def mode(label):
                client.request(SETTINGS_APPLY, 1,
                               integers(client.settings['revision'], 1, index, choices[label]))
                assert next(x for x in client.settings['items'] if x['index'] == index)['value'] == label

            mode('カナ漢')
            client.key(1, ord('A'), ord('a'))
            ascii_text = client.states[1]['preedit']
            print('KANA mode / ASCII A keyChar / preedit=' + repr(ascii_text), flush=True)
            assert ascii_text == 'ａ', ascii_text
            client.key(1, 27, 0xff1b)
            assert client.states[1]['preedit'] == ''
            client.key(1, ord('A'), ord('ﾁ'))
            kana_text = client.states[1]['preedit']
            print('KANA mode / halfwidth kana A keyChar / preedit=' + repr(kana_text), flush=True)
            assert kana_text == 'ち', kana_text
            assert commit_text(client.key(1, 10, 10)) == [(1, 'ち')]

            # Standard kana positions T=ka, Y=n, D=shi; AT key adds dakuten.
            for code, char in ((ord('T'), 'ｶ'), (ord('Y'), 'ﾝ'), (ord('D'), 'ｼ'), (512, 'ﾞ')):
                client.key(1, code, ord(char))
            assert client.states[1]['preedit'] == 'かんじ', client.states[1]
            client.key(1, 32, 32); client.key(1, 32, 32)
            converted = client.states[1]['preedit']
            assert converted == '漢字', converted
            assert commit_text(client.key(1, 10, 10)) == [(1, converted)]
            print('PASS kana keyChar / dakuten / reading=かんじ / LE commit=漢字', flush=True)

            mode(original)
            print('RESTORED setting=' + repr(original), flush=True)
            # GUI setting-window return changes LE focus. Reproduce that here.
            client.request(FOCUS, 1, integers(0))
            client.request(FOCUS, 1, integers(1))
            client.type(1, 'kanji')
            assert client.states[1]['preedit'] == 'かんじ', client.states[1]
            client.key(1, 32, 32); client.key(1, 32, 32)
            restored_text = client.states[1]['preedit']
            restored_commits = commit_text(client.key(1, 10, 10))
            print('RESTORED romaji preedit=' + repr(restored_text) +
                  ' commits=' + repr(restored_commits), flush=True)
            # Learning may change the first candidate; compare the actual LE
            # preedit and commit, not a hard-coded candidate after prior commits.
            assert restored_text and restored_commits == [(1, restored_text)]
            print('PASS restored original mode / romaji input / LE commit=' + restored_text, flush=True)
            client.request(STOP)
        finally:
            client.close()
    print('PASS isolated kana-keychar diagnostic; fresh tmpfs only; worker log=' + tag + '.log')


if __name__ == '__main__':
    main()
