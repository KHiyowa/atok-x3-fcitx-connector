#!/usr/bin/env python3
"""Run isolated genuine DicUT registration, listing, and conversion acceptance."""
import argparse
import json
import os
import re
import shutil
import subprocess
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests/ipc'))
sys.path.insert(0, str(ROOT / 'tools'))
from check_worker import worker  # noqa: E402
from ipc_client import Client, CREATE, FOCUS, DESTROY, STOP, integers  # noqa: E402


def external_file(path):
    resolved = path.expanduser().resolve(strict=True)
    if resolved == ROOT or ROOT in resolved.parents:
        raise SystemExit(f'fixture/evidence must stay outside repository: {resolved}')
    return resolved


def one_segment_evidence(word, before, left, right):
    """Assess behavioral evidence for one active bunsetsu from LE snapshots.

    This deliberately does not claim an internal engine segment count: it
    requires the complete target preedit to remain reverse-active across both
    public bunsetsu-navigation directions.
    """
    snapshots = {'before': before, 'left': left, 'right': right}
    utf16_units = len(word.encode('utf-16-le')) // 2
    checks = {}
    for name, snapshot in snapshots.items():
        preedit = snapshot.get('preedit') if isinstance(snapshot, dict) else None
        feedback = snapshot.get('feedback') if isinstance(snapshot, dict) else None
        checks[name] = {
            'preedit_matches_target': preedit == word,
            'feedback_length_matches_utf16_units': isinstance(feedback, list) and len(feedback) == utf16_units,
            'all_utf16_units_reverse_active': isinstance(feedback, list) and
                len(feedback) == utf16_units and all(type(value) is int and value & 1 for value in feedback),
        }
    verified = all(all(result.values()) for result in checks.values())
    return {
        'verified': verified,
        'segment_count': 1 if verified else None,
        'source': 'LE_preedit_active_range_and_bunsetsu_navigation',
        'source_description': 'behavioral judgment from public LE snapshots and bunsetsu navigation; not an internal engine segment-count field',
        'observations': {
            'snapshots': snapshots,
            'target': word,
            'target_utf16_units': utf16_units,
            'checks': checks,
        },
    }


def parse_capture_frames(gui_text):
    """Parse every ``DICUT_CAPTURE`` line into (event, command, ints, strings).

    The genuine product shim (src/propertyaux/shim.c) emits these frames on its
    stderr whenever ``ATOK_DICUT_CAPTURE_PAYLOAD=1`` is set.  Both the full
    registration decoder and the post-restart listing check in the installed
    runner consume the exact same frames, so the parsing lives here once.
    """
    frame_re = re.compile(r'DICUT_CAPTURE event=(\w+) .*?command=0x([0-9a-fA-F]+) ni=(\d+) ns=(\d+) ints=([0-9,]*)(.*)')
    frames = []
    for line in gui_text.splitlines():
        match = frame_re.search(line)
        if not match:
            continue
        event, cmd, ni, ns, ints, tail = match.groups()
        strings = []
        for index, value in re.findall(r'\bstr(\d+)_utf16be=([0-9a-fA-F]*)', tail):
            if int(index) != len(strings) or len(value) % 4:
                raise ValueError('malformed captured UTF-16 string sequence')
            try:
                strings.append(bytes.fromhex(value).decode('utf-16-be', errors='strict'))
            except (ValueError, UnicodeDecodeError) as error:
                raise ValueError('invalid captured UTF-16 string') from error
        values = [int(value) for value in ints.split(',') if value]
        if len(values) != int(ni) or len(strings) != int(ns):
            raise ValueError('captured frame count mismatch')
        frames.append({'event': event, 'command': int(cmd, 16), 'ints': values, 'strings': strings})
    return frames


def decode_registration_evidence(gui_text, target):
    """Validate captured native DicUT frames; never infer fields from GUI text."""
    supported_pos_codes = {'固有人他': 4}
    try:
        expected_pos_code = supported_pos_codes[target['part_of_speech']]
    except (KeyError, TypeError) as error:
        raise ValueError('unsupported part-of-speech label') from error
    frames = parse_capture_frames(gui_text)

    resolved = []
    for dicset in frames:
        if dicset['event'] != 'aux_reply' or dicset['command'] != 0xff200001 or len(dicset['ints']) != 7 or len(dicset['strings']) != 26:
            continue
        fields = dict(zip(dicset['strings'][2::2], dicset['strings'][3::2]))
        set_name = fields.get('辞書セット名称', '')
        if len(set_name) >= 2 and set_name[0] == set_name[-1] == '"':
            set_name = set_name[1:-1]
        user_value = fields.get('ユーザー辞書', '')
        if set_name != target['dictionary_set'] or not user_value.startswith('1,'):
            continue
        basename = user_value[2:]
        if basename and '/' not in basename and basename not in ('.', '..'):
            resolved.append((dicset, set_name, user_value, basename))
    if not resolved:
        raise ValueError('actual dictionary-set/user-dictionary resolution mismatch')
    if len({row[3] for row in resolved}) != 1:
        raise ValueError('ambiguous user-dictionary basename for target set')
    dicset, set_name, user_value, basename = resolved[0]

    requests = [f for f in frames if f['event'] == 'aux_request' and f['command'] == 0x0520002c]
    if len(requests) != 1:
        raise ValueError('expected exactly one genuine registration request')
    request = requests[0]
    strings = request['strings']; ints = request['ints']
    if (len(ints) != 7 or ints[0:3] != [7, 3, 0x0520002c] or ints[4] != expected_pos_code
            or strings != [basename, target['reading'], target['word']]):
        raise ValueError('registration payload does not match actual target and resolved dictionary')
    acks = [f for f in frames if f['event'] == 'aux_reply' and f['command'] == 0x0520002c]
    if (len(acks) != 1 or len(acks[0]['ints']) != 6
            or acks[0]['ints'][2] != 0x0530002c or acks[0]['ints'][3] != ints[3]
            or not acks[0]['ints'][4]):
        raise ValueError('registration ACK missing, mismatched, or unsuccessful')
    listings = [f for f in frames if f['event'] == 'aux_reply' and f['command'] == 0x05200001
                and f['strings'] == [target['reading'], target['word']]]
    if len(listings) != 1 or len(listings[0]['ints']) != 12 or listings[0]['ints'][9] != expected_pos_code:
        raise ValueError('actual single-row listing does not match target and POS')
    return {'registration_strings': strings,
            'listed_entry': {'word': target['word'], 'reading': target['reading'], 'part_of_speech_code': listings[0]['ints'][9]},
            'dictionary_resolution': {'source': 'real_le_dicset_reply', 'set_name': set_name,
                                      'user_dictionary_basename': basename,
                                      'observations': {'dictionary_reply_command': dicset['command'],
                                                       'user_dictionary_value': user_value}}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fixture', type=Path, required=True)
    parser.add_argument('--output-dir', type=Path, required=True)
    args = parser.parse_args()
    fixture = external_file(args.fixture)
    target = json.loads(fixture.read_text(encoding='utf-8'))
    for key in ('word', 'reading', 'romaji', 'dictionary_set', 'part_of_speech'):
        if not isinstance(target.get(key), str) or not target[key]:
            raise SystemExit(f'invalid fixture field: {key}')
    output = args.output_dir.expanduser().absolute()
    if output.exists():
        if output.is_symlink() or not output.is_dir() or any(output.iterdir()):
            raise SystemExit(f'output directory must be new and empty: {output}')
    else:
        output.mkdir(parents=True, mode=0o700)
    output = external_file(output)
    os.chmod(output, 0o700)

    if target.get('expected_segment_count') != 1:
        raise SystemExit('fixture expected_segment_count must be 1')
    stage = Path(os.environ.get('ATOK_DICUT_STAGE', ROOT / 'build/dicut-initial-ready-20261015-01')).expanduser().resolve(strict=True)
    relay = Path(os.environ.get('ATOK_DICUT_RELAY_BINARY', ROOT / 'build/dicut-check-20261015/test_dicut_relay')).expanduser().resolve(strict=True)
    trial = output / 'trial'
    command = [sys.executable, str(ROOT / 'tools/probe/run_dicut_initial_view.py'), '--via-aux-service',
               '--normal-romaji', target['romaji'], '--capture-ui', '--ui-click', '915,405',
               '--register-fixture', str(fixture), '--post-convert', '--output-dir', str(trial)]
    env = os.environ.copy()
    env.update(ATOK_DICUT_STAGE=str(stage), ATOK_DICUT_RELAY_BINARY=str(relay))
    subprocess.run(command, env=env, check=True)
    child = json.loads((trial / 'summary.json').read_text(encoding='utf-8'))
    for key in ('real_gui', 'real_le', 'fresh_tmpfs', 'network_none', 'product_readonly', 'via_aux_service'):
        if child.get(key) is not True:
            raise ValueError(f'child-runner did not attest {key}')
    gui_text = (trial / 'gui.log').read_text(errors='replace')
    registration = decode_registration_evidence(gui_text, target)
    post = json.loads((trial / 'post-conversion.json').read_text(encoding='utf-8'))
    if post.get('session') != 100 or post.get('source') != 'LE_IMM_COMMIT':
        raise ValueError('post conversion is not same-worker session 100 LE commit')
    steps = post.get('steps', [])
    space_indices = [i for i, step in enumerate(steps) if step.get('key_char') == 32]
    if not space_indices:
        raise ValueError('post-conversion Space evidence missing')
    space_index = space_indices[-1]
    navigation = steps[space_index + 1:space_index + 3]
    if len(navigation) != 2 or [step.get('key_char') for step in navigation] != [0xff53, 0xff51]:
        raise ValueError('post-conversion ShiftRight / ShiftLeft evidence missing')
    before, right, left = (steps[space_index]['snapshot'], navigation[0]['snapshot'], navigation[1]['snapshot'])
    segment = one_segment_evidence(target['word'], before, left, right)
    if not segment['verified']:
        raise ValueError('public LE snapshots do not verify one active segment')
    segment['observations']['navigation'] = [
        {'key_char': step['key_char'], 'modifiers': step['modifiers']} for step in navigation]
    if any(item['modifiers'] != 1 for item in segment['observations']['navigation']):
        raise ValueError('bunsetsu right/left navigation must use modifier 1')
    commits = [text for step in steps for text in step.get('commits', [])]
    if commits != [target['word']]:
        raise ValueError('actual LE commits must contain exactly the target once')
    trial_summary = dict(child)
    for key in ('registration.log', 'listing.log', 'conversion.log'):
        (output / key).write_text(gui_text if key != 'conversion.log' else (trial / 'aux-service.log').read_text(errors='replace'), encoding='utf-8')
    shutil.copyfile(trial / 'post-conversion.json', output / 'post-conversion.json')
    (output / 'segment.json').write_text(json.dumps(segment, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    trial_summary.update(registration)
    trial_summary.update({'status': 'passed', 'same_store': True, 'list_from_real_le': True,
                          'registration_aux_index': 5, 'registration_source': 'genuine_DicUTAux',
                          'registration_command': 0x0520002c, 'registered_dictionary_set': target['dictionary_set'],
                          'part_of_speech_label': target['part_of_speech'],
                          'part_of_speech_code': registration['listed_entry']['part_of_speech_code'],
                          'conversion_preedit': before.get('preedit'), 'committed_text': commits[0],
                          'commit_source': 'LE_IMM_COMMIT', 'converted_segment_count': segment['segment_count'],
                          'segment_evidence': segment})
    (output / 'summary.json').write_text(json.dumps(trial_summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
