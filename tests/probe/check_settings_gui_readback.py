#!/usr/bin/env python3
"""Assert one changed setting in captured genuine-GUI IPC evidence.

This verifies Save/Finish and a newly created GUI context's Get. It does not
claim actual input effects, a worker restart, or desktop/tray verification.
"""
import argparse
import json
from pathlib import Path


def value(event, section, key):
    strings = event.get('aux', {}).get('strings', [])
    if not strings or strings[0] != section:
        return None
    assert len(strings) % 2 == 1, 'malformed section block'
    values = [strings[i + 1] for i in range(1, len(strings) - 1, 2) if strings[i] == key]
    assert len(values) <= 1, 'ambiguous duplicate setting in reply'
    return values[0] if values else None


def command(event):
    ints = event.get('aux', {}).get('ints', [])
    return ints[2] if len(ints) >= 3 else None


def done(events, request):
    replies = [e for e in events if e.get('direction') == 'worker_to_client' and
               (e.get('request'), e.get('session')) == (request['request'], request['session'])]
    assert not any(e['type'] == 104 for e in replies), 'request received ERROR'
    completions = [e for e in replies if e['type'] == 105]
    assert len(completions) == 1 and completions[0].get('code', 0) == 0, 'missing successful DONE'
    return replies


def acknowledged(events, request, reply_command):
    replies = [e for e in done(events, request) if e['type'] == 106]
    echo = request['aux']['ints'][3]
    assert len(replies) == 1, 'missing unique real AUX acknowledgement'
    aux = replies[0]['aux']
    assert aux['index'] == 4 and aux['strings'] == []
    assert aux['ints'] == [6, 0, reply_command, echo, 1, 0], 'unexpected real LE acknowledgement'


def check(events, section, key, expected):
    saves = [(i, e) for i, e in enumerate(events) if e.get('direction') == 'client_to_worker' and
             e.get('type') == 11 and command(e) == 0x04200004 and value(e, section, key) == expected]
    assert len(saves) == 1, 'expected exactly one changed-value Save'
    save_index, save = saves[0]
    editing = save['session']
    creates = [(i, e) for i, e in enumerate(events) if e.get('direction') == 'client_to_worker' and
               e.get('type') == 15]
    editing_create = next((e for i, e in creates if i < save_index and e['session'] == editing), None)
    assert editing_create is not None, 'Save did not use an observed native GUI role'
    done(events, editing_create)
    before = [value(e, section, key) for e in events[:save_index] if
              e.get('direction') == 'worker_to_client' and e.get('type') == 106 and
              e.get('session') == editing and command(e) == 0x04300003]
    before = [v for v in before if v is not None]
    assert before and before[-1] != expected, 'no observed baseline change'
    acknowledged(events, save, 0x04300004)
    finish_index, finish = next((i, e) for i, e in enumerate(events) if i > save_index and
                               e.get('direction') == 'client_to_worker' and e.get('type') == 11 and
                               e.get('session') == editing and command(e) == 0x0420000a)
    acknowledged(events, finish, 0x0430000a)
    create_index, create = next((i, e) for i, e in creates if i > finish_index and e['session'] != editing)
    done(events, create)
    for event in events[create_index + 1:]:
        if (event.get('direction') == 'worker_to_client' and event.get('type') == 106 and
                event.get('session') == create['session'] and command(event) == 0x04300003):
            observed = value(event, section, key)
            if observed is not None:
                request = next(e for e in events[create_index + 1:] if
                               e.get('direction') == 'client_to_worker' and e.get('type') == 8 and
                               (e.get('request'), e.get('session')) == (event['request'], event['session']))
                done(events, request)
                assert observed == expected, f'new GUI Get mismatch: expected={expected!r}, observed={observed!r}'
                return dict(section=section, key=key, baseline=before[-1], saved=expected,
                            reopened=observed, editing_session=editing, reopened_session=create['session'])
    raise AssertionError('no matching setting Get from the newly created GUI context')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--frames', type=Path, required=True)
    parser.add_argument('--section', required=True)
    parser.add_argument('--key', required=True)
    parser.add_argument('--expected', required=True)
    args = parser.parse_args()
    result = check(json.loads(args.frames.read_text()), args.section, args.key, args.expected)
    print('PASS GUI setting Save/Finish/reopen:', json.dumps(result, ensure_ascii=False))


if __name__ == '__main__':
    main()
