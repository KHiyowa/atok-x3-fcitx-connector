#!/usr/bin/env python3
"""Register an external target through DicUT AAP, list it, and convert one segment.

No user-specified entry is embedded in repository fixtures. Pass a target JSON
outside the repository and a new output directory for disposable real-LE tests.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--fixture', type=Path, required=True)
parser.add_argument('--output-dir', type=Path, required=True)
args = parser.parse_args()
fixture = args.fixture.resolve(strict=True)
assert ROOT not in fixture.parents, 'keep user entry data outside the repository'
target = json.loads(fixture.read_text())
assert target['expected_segment_count'] == 1
output = args.output_dir.resolve()
subprocess.run([sys.executable, str(ROOT / 'tools/probe/run_dicut_registration.py'),
                '--fixture', str(fixture), '--output-dir', str(output)], check=True)
report = json.loads((output / 'summary.json').read_text())
for key in ('fresh_tmpfs', 'network_none', 'product_readonly', 'same_store', 'list_from_real_le'):
    assert report[key] is True, (key, report)
assert report['registration_aux_index'] == 5
assert report['registration_source'] == 'genuine_DicUTAux'
assert report['registration_command'] & 0xffff0000 == 0x05200000
assert report['registered_dictionary_set'] == target['dictionary_set']
resolution = report['dictionary_resolution']
assert resolution['source'] in ('fresh_profile', 'real_le_dicset_reply')
assert resolution['set_name'] == target['dictionary_set']
assert resolution['user_dictionary_basename']
assert resolution['observations'], 'do not infer the dictionary from the literal prefix 1'
assert report['registration_strings'] == [resolution['user_dictionary_basename'],
                                           target['reading'], target['word']]
assert report['part_of_speech_label'] == target['part_of_speech']
assert isinstance(report['part_of_speech_code'], int)
row = report['listed_entry']
assert row['word'] == target['word']
assert row['reading'] == target['reading']
assert row['part_of_speech_code'] == report['part_of_speech_code']
assert report['conversion_preedit'] == target['word']
assert report['committed_text'] == target['word']
assert report['commit_source'] == 'LE_IMM_COMMIT'
assert report['converted_segment_count'] == 1
segment = report['segment_evidence']
assert segment['verified'] is True
assert segment['source'] and segment['source'] != 'commit_text_only'
assert segment['observations'], 'single segment needs LE-backed observations, not text equality'
assert [(key['key_char'], key['modifiers']) for key in segment['observations']['navigation']] == [
    (0xff53, 1), (0xff51, 1)], 'use ATOK bunsetsu navigation, not boundary resizing'
for filename in ('registration.log', 'listing.log', 'conversion.log', 'segment.json'):
    assert (output / filename).is_file(), filename
print('PASS DicUT registration, real-LE list entry, and one-segment conversion/commit')
print('NOTE: disposable store only; host GUI editing is a separate manual confirmation')
