#!/usr/bin/env python3
"""Real-LE input-character-type regression; run only in an isolated container.

This is not a genuine GUI/Fcitx test. It checks actual commits separately from
profile readback, before and after an actual worker restart on a fresh store.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests/ipc'))
from check_worker import Client, aux_request, CREATE, FOCUS, DESTROY, STOP, COMMIT, FORWARD, integers
from check_kana_save import response
from check_dicset_compat import get


def stored_bitmask(store, setting):
    """Read only the tested key from this test's freshly created private store."""
    files = list(store.glob('users/*/atokx3.aen'))
    assert len(files) == 1, 'expected one synthetic account profile'
    section = None
    values = []
    for line in files[0].read_text(encoding='utf-8').splitlines():
        if line.startswith('[') and line.endswith(']'):
            section = line[1:-1]
        key, separator, value = line.partition('=')
        if section == '入力・変換' and separator and key == setting:
            values.append(value)
    assert len(values) == 1 and values[0] and set(values[0]) <= {'0', '1'}, values
    return values[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary', type=Path, required=True)
    parser.add_argument('--le-library', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--isolated', action='store_true', required=True)
    effects = parser.add_mutually_exclusive_group()
    effects.add_argument('--punctuation', action='store_true',
                         help='regress the GUI-observed four-bit punctuation values instead')
    effects.add_argument('--space', action='store_true',
                         help='check all-fullwidth/all-halfwidth space flags and real engine output')
    parser.add_argument('--existing-context', action='store_true',
                        help='create and focus the ordinary input context BEFORE changing settings')
    parser.add_argument('--refocus-after-save', action='store_true',
                        help='test a public FOCUS out/in cycle without destroying the existing context')
    parser.add_argument('--second-existing-context', action='store_true',
                        help='also verify a second, initially unfocused ordinary context')
    parser.add_argument('--busy-finish-check', action='store_true',
                        help='require Finish rejection while the existing context has synthetic preedit')
    parser.add_argument('--bulk-readback', action='store_true',
                        help='also check a mixed section request and a newly created GUI role')
    args = parser.parse_args()
    if args.refocus_after_save and not args.existing_context:
        parser.error('--refocus-after-save requires --existing-context')
    if args.second_existing_context and not args.existing_context:
        parser.error('--second-existing-context requires --existing-context')
    if args.busy_finish_check and not args.existing_context:
        parser.error('--busy-finish-check requires --existing-context')
    output = args.output_dir.resolve()
    if Path('/tmp/opencode') not in output.parents or ROOT in output.parents:
        parser.error('fresh output must resolve below /tmp/opencode, outside the repository')
    output.mkdir(mode=0o700, parents=True, exist_ok=False)
    results = []
    cases = [('ひらがな', 'aiu', 'あいう'), ('全角カタカナ', 'aiu', 'アイウ'),
             ('半角カタカナ', 'aiu', 'ｱｲｳ'), ('全角英数', 'aiu', 'ａｉｕ'), ('半角英数', 'aiu', 'aiu')]
    setting = '入力文字種'
    if args.punctuation:
        setting = '句読点モード'
        cases = [('1111', 'a.,/[]', 'あ。、・「」'), ('0111', 'a.,/[]', 'あ．、・「」'),
                 ('1011', 'a.,/[]', 'あ。，・「」'), ('1101', 'a.,/[]', 'あ。、／「」'),
                 ('1110', 'a.,/[]', 'あ。、・［］'), ('0000', 'a.,/[]', 'あ．，／［］')]
    if args.space:
        setting = 'スペースキー全角入力'
        cases = [('11111', ' ', '　'), ('00000', ' ', ' ')]
    for number, (target, word, expected) in enumerate(cases):
        case_dir = output / str(number)
        case_dir.mkdir(mode=0o700)
        store = case_dir / 'store'
        store.mkdir(mode=0o700)
        row = dict(setting=setting, target=target, input=word, expected=expected, observations=[],
                   existing_context=args.existing_context,
                   readback='unverified', effect='unverified', gui='unverified', fcitx='unverified')
        results.append(row)
        for generation in range(2):
            socket = case_dir / f'worker-{generation}.sock'
            log = (case_dir / f'worker-{generation}.log').open('x')
            transcript = (case_dir / f'ipc-{generation}.jsonl').open('x')
            environment = dict(os.environ, ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE='1', ATOK_IPC_DIAG='1')
            process = subprocess.Popen(['/lib32/ld-linux.so.2', '--library-path',
                                        '/lib32:/usr/lib32:/opt/atokx3/lib/server',
                                        str(args.worker_binary), str(args.le_library), str(socket),
                                        '--native-store', str(store), '--native-gui'],
                                       env=environment, stdout=log, stderr=subprocess.STDOUT)
            client = None
            observed = dict(generation=generation, worker_pid=process.pid)
            row['observations'].append(observed)
            try:
                deadline = time.monotonic() + 15
                while not socket.exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError(f'worker startup failed; see {log.name}')
                    time.sleep(0.02)
                client = Client(socket, transcript=transcript)
                client.request(CREATE, 1)
                if args.existing_context:
                    client.request(CREATE, 3)
                    if args.second_existing_context:
                        client.request(CREATE, 4)
                        client.request(FOCUS, 4, integers(1))
                    client.request(FOCUS, 3, integers(1))
                client.request(15, 2)
                if generation == 0:
                    if args.punctuation or args.space:
                        observed['baseline_store_value'] = stored_bitmask(store, setting)
                        _, baseline = get(client, 2, [5, 2, 0x04200003, 30, 1], ['入力・変換', setting])
                        observed['baseline_readback'] = baseline
                    # Keep the input method explicit so a kana baseline cannot
                    # make this a keyboard-layout rather than script test.
                    texts = ['入力・変換', '漢字入力モード', 'Ｒ漢', '入力文字種', target]
                    if args.punctuation or args.space:
                        texts = ['入力・変換', '漢字入力モード', 'Ｒ漢', '入力文字種', 'ひらがな', setting, target]
                    response(client.request(11, 2, aux_request([5, len(texts), 0x04200004, 30, (len(texts)-1)//2], texts)),
                             2, 0x04200004, 30)
                    if args.punctuation or args.space:
                        _, before_finish = get(client, 2, [5, 2, 0x04200003, 30, 1], ['入力・変換', setting])
                        observed['pre_finish_readback'] = before_finish
                        observed['pre_finish_store_value'] = stored_bitmask(store, setting)
                    if args.busy_finish_check:
                        client.key(3, ord('A'), ord('a'))
                        before_busy = dict(client.states[3])
                        assert before_busy['preedit'], 'synthetic busy fixture did not compose'
                        rejected = client.request(11, 2, aux_request([4, 0, 0x0420000a, 37]),
                                                  expected_error=3)
                        assert client.states[3] == before_busy, 'rejected Finish changed composition state'
                        assert not any(kind in (COMMIT, FORWARD) for kind, sid, v in rejected)
                        client.key(3, 27, 27)
                        assert not client.states[3]['preedit'] and not client.states[3]['visible']
                        observed['busy_finish_rejected_without_text_change'] = True
                    finish_events = client.request(11, 2, aux_request([4, 0, 0x0420000a, 37]))
                    response(finish_events, 2, 0x0420000a, 37)
                    observed['finish_emitted_text'] = [
                        (kind, sid, value) for kind, sid, value in finish_events
                        if kind in (COMMIT, FORWARD)]
                    assert not observed['finish_emitted_text'], 'Finish changed application text'
                observed['phase'] = 'readback'
                _, values = get(client, 2, [5, 2, 0x04200003, 30, 1], ['入力・変換', setting])
                observed['readback'] = values
                observed['readback_matches'] = values == ['入力・変換', setting, target]
                if args.bulk_readback:
                    if 'pre_finish_readback' in observed:
                        # Save stages the edit; Main Finish flushes the profile.
                        # Before Finish Get must reflect the still-live file,
                        # not a fabricated last-Save cache or the future value.
                        observed['readback_matches'] &= (
                            observed['baseline_store_value'] == observed['pre_finish_store_value'] and
                            observed['baseline_readback'] == ['入力・変換', setting, observed['baseline_store_value']] and
                            observed['pre_finish_readback'] == ['入力・変換', setting, observed['pre_finish_store_value']])
                    if args.punctuation or args.space:
                        observed['post_finish_store_value'] = stored_bitmask(store, setting)
                        observed['readback_matches'] &= observed['post_finish_store_value'] == target
                    # Include a scalar and unknown key so a mask reply adapter
                    # cannot replace the whole section or reorder its fields.
                    keys = [setting, '漢字入力モード', 'connector-readback-unknown']
                    query = ['入力・変換'] + keys
                    request = [5, len(query), 0x04200003, 30, len(keys)]
                    _, original = get(client, 2, [5, 2, 0x04200003, 30, 1],
                                      ['入力・変換', 'connector-readback-unknown'])
                    for sid in (2, 5):
                        if sid == 5:
                            client.request(15, sid)
                        _, bulk = get(client, sid, request, query)
                        observed[f'bulk_readback_{sid}'] = bulk
                        match = (bulk == ['入力・変換', setting, target, '漢字入力モード', 'Ｒ漢',
                                          'connector-readback-unknown', original[2]])
                        observed['readback_matches'] &= match
                        if sid == 5:
                            client.request(DESTROY, sid)
                observed['phase'] = 'input'
                if args.refocus_after_save:
                    client.request(FOCUS, 3, integers(0))
                    client.request(FOCUS, 3, integers(1))
                    observed['refocused_same_context'] = True
                if not args.existing_context:
                    client.request(CREATE, 3)
                    client.request(FOCUS, 3, integers(1))
                events = []
                for char in word:
                    events += client.key(3, ord(char.upper()), ord(char))
                events += client.key(3, 10, 10)
                observed['commit'] = ''.join(value for kind, sid, value in events if kind == COMMIT and sid == 3)
                observed['forwarded'] = [value for kind, sid, value in events if kind == FORWARD and sid == 3]
                observed['effect_matches'] = observed['commit'] == expected
                if args.space:
                    # An ASCII Space may be forwarded rather than committed by
                    # LE. Keep that source explicit: it is not app text readback.
                    observed['effect_source'] = 'LE_commit_or_original_space_forward'
                    observed['effect_matches'] |= (expected == ' ' and observed['commit'] == '' and
                                                   (32, 32, 0) in observed['forwarded'])
                if args.second_existing_context:
                    client.request(FOCUS, 4, integers(1))
                    second_events = []
                    for char in word:
                        second_events += client.key(4, ord(char.upper()), ord(char))
                    second_events += client.key(4, 10, 10)
                    second_commit = ''.join(v for kind, sid, v in second_events if kind == COMMIT and sid == 4)
                    second_forward = [v for kind, sid, v in second_events if kind == FORWARD and sid == 4]
                    second_matches = second_commit == expected
                    if args.space:
                        second_matches |= expected == ' ' and second_commit == '' and (32, 32, 0) in second_forward
                    observed['second_context'] = dict(session=4, commit=second_commit,
                                                     forwarded=second_forward, effect_matches=second_matches)
                    observed['effect_matches'] &= second_matches
                observed['phase'] = 'complete'
            except Exception as error:
                observed['error'] = str(error)
                if observed.get('phase') == 'readback':
                    row['readback'] = 'failed'
                elif observed.get('phase') == 'input':
                    row['effect'] = 'failed'
                break
            finally:
                if client is not None:
                    try:
                        for sid in (5, 4, 3, 2, 1):
                            if sid in client.states:
                                client.request(DESTROY, sid)
                        client.request(STOP)
                    finally:
                        client.close()
                observed['worker_exit'] = process.wait(timeout=20)
                transcript.close()
                log.close()
                assert observed['worker_exit'] == 0, observed
        else:
            row['readback'] = 'passed' if all(o['readback_matches'] for o in row['observations']) else 'failed'
            row['effect'] = 'passed' if all(o['effect_matches'] for o in row['observations']) else 'failed'
        with (output / f'case-{number}.json').open('x') as handle:
            json.dump(row, handle, ensure_ascii=False, indent=2)
        print(target, 'readback=' + row['readback'], 'effect=' + row['effect'], flush=True)
    with (output / 'summary.json').open('x') as handle:
        json.dump(results, handle, ensure_ascii=False, indent=2)
    assert all(row['readback'] == row['effect'] == 'passed' for row in results), results


if __name__ == '__main__':
    main()
