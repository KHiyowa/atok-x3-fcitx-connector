#!/usr/bin/env python3
"""Fresh-store real-worker acceptance: GUI sees a usable learning dictionary.

The fixture is external, as in check_dicset_compat.py. Record all observations
before asserting so a failing run also distinguishes focus and learning effects.
"""
import argparse
import json
import pathlib
import uuid

from check_dicset_compat import get, finish, CREATE_GUI
from check_worker import worker, Client, CREATE, FOCUS, LOOKUP, DESTROY, integers, convert, commit_text, aux_request
from check_kana_save import response


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary', type=pathlib.Path, required=True)
    parser.add_argument('--fixture', type=pathlib.Path, required=True)
    parser.add_argument('--output', type=pathlib.Path, required=True)
    parser.add_argument('--save-userdic', action='store_true',
                        help='also roundtrip the exact GUI learning target through native Save/Finish')
    args = parser.parse_args()
    fixture = json.loads(args.fixture.read_text())
    keys, sections = fixture['keys_utf8'], fixture['section_utf8']
    assert len(keys) == len(set(keys)) == 23 and len(sections) == 10
    assert 'ユーザー辞書' in keys and '学習' in keys
    args.output.parent.mkdir(parents=True, exist_ok=True)
    # Exclusive creation preserves previous observations even when a test fails.
    with args.output.open('x', encoding='utf-8') as output:
        observations = {}
        with worker('userdic-connection-' + uuid.uuid4().hex[:12],
                    allow_native_save=True, worker_binary=args.worker_binary) as path:
            client = Client(path)
            try:
                client.request(CREATE, 1)
                client.request(CREATE_GUI, 2)

                def observe(label):
                    rows = []
                    for index, section in enumerate(sections):
                        request = [5, 24, 0x04200003, 5 + index, 23]
                        _, raw = get(client, 1, request, [section] + keys)
                        _, gui = get(client, 2, request, [section] + keys)
                        _, after = get(client, 1, request, [section] + keys)
                        assert raw == after, 'GUI Get must not alter normal-role properties'
                        assert gui[0] == section and gui[1::2] == keys
                        rows.append({'section': section,
                                     'raw': dict(zip(raw[1::2], raw[2::2])),
                                     'gui': dict(zip(gui[1::2], gui[2::2]))})
                    observations[label] = rows

                observe('before_focus')
                client.request(FOCUS, 1, integers(1))
                observe('after_focus')
                convert(client, 1, 'kanji')
                assert client.states[1]['candidates'][2] == '幹事'
                assert commit_text(client.request(LOOKUP, 1, integers(1, 3))) == [(1, '幹事')]
                observe('after_learning')
                convert(client, 1, 'kanji')
                assert client.states[1]['candidates'][0] == '幹事'
                client.key(1, 27, 0xff1b)
                if args.save_userdic:
                    targets = [row['gui']['ユーザー辞書']
                               for row in observations['after_learning']]
                    for index, target in enumerate(targets):
                        assert target.partition(',')[2], 'refuse to Save an unnamed learning target'
                        response(client.request(11, 2, aux_request(
                            [5, 3, 0x04200004, 5 + index, 1],
                            [sections[index], 'ユーザー辞書', target])), 2, 0x04200004, 5 + index)
                    response(client.request(11, 2, aux_request(
                        [4, 0, 0x0420000a, 0])), 2, 0x0420000a, 0)
                    observe('after_save')
                    assert [row['gui']['ユーザー辞書']
                            for row in observations['after_save']] == targets
                    # Recreate the real input context, not just its cached snapshot.
                    client.request(DESTROY, 1)
                    client.request(CREATE, 1)
                    client.request(FOCUS, 1, integers(1))
                    convert(client, 1, 'kanji')
                    assert client.states[1]['candidates'][0] == '幹事', 'Save changed the learning target'
                    client.key(1, 27, 0xff1b)
                finish(client, [2, 1])
            finally:
                client.close()
                json.dump(observations, output, ensure_ascii=False, indent=2)
                output.write('\n')
    # The standard set must identify its dictionary, not merely report learning=on.
    # Do not require a hardcoded filename: the actual learning target is authoritative.
    for phase, rows in observations.items():
        for row in rows:
            value = row['gui']['ユーザー辞書']
            number, separator, name = value.partition(',')
            assert separator and number == '1' and name.strip(), (
                phase, row['section'], 'GUI learning target has no dictionary name', value)
            assert '/' not in name and '\\' not in name and ',' not in name
            for key, actual in row['raw'].items():
                if key not in ('ユーザー辞書', '辞書セット名称') and not key.startswith('システム辞書'):
                    assert row['gui'][key] == actual, ('unrelated property changed', key)
    print('PASS: GUI learning target is named before/after focus and learning; normal role unchanged')


if __name__ == '__main__':
    main()
