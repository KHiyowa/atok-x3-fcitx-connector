#!/usr/bin/env python3
"""Sequential fresh-store diagnostic; never connect to an existing user store."""
import argparse
import json
import os
import pathlib
import re
import subprocess
import sys
import uuid

ROOT = pathlib.Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('schema', type=pathlib.Path)
    parser.add_argument('--section', required=True)
    parser.add_argument('--key', required=True)
    args = parser.parse_args()
    document = json.loads(args.schema.read_text())
    items = [x for x in document['items'] if x['section'] == args.section and x['key'] == args.key]
    if len(items) != 1 or items[0]['codec'] != 2 or len(items[0]['enum']) != 2:
        parser.error('diagnostic requires exactly one two-choice codec-2 item')
    labels = [x['label'] for x in items[0]['enum']]
    if not all(labels) or len(set(labels)) != 2:
        parser.error('ambiguous enum labels')
    external = pathlib.Path(os.environ['ATOK_EXTERNAL_DIR']).resolve()
    if external == ROOT or ROOT in external.parents:
        parser.error('external assets must be outside repository')
    tag = 'property-' + uuid.uuid4().hex[:12]
    store = external / 'connector-stores' / tag
    if store.exists():
        parser.error('fresh store unexpectedly exists')
    logs = []

    def run(label, value=None):
        command = [sys.executable, str(ROOT / 'tools/probe/run_probe.py'), 'property',
                   '--store', tag, '--tag', tag + '-' + label, '--exit-style', 'quick',
                   '--property-section', args.section, '--property-key', args.key]
        if value is not None:
            command += ['--property-value', value]
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=45)
        logs.append(tag + '-' + label + '.log')
        if result.returncode:
            raise RuntimeError(result.stdout + result.stderr)
        output = (ROOT / 'tools/probe' / logs[-1]).read_text()
        values = re.findall(r'^property_string encoding=\d+ length=\d+ text=(.*)$', output, re.M)
        if len(values) < 3 or values[-3:-1] != [args.section, args.key]:
            raise RuntimeError('unexpected Get section/key or string count')
        return values[-1]

    original = run('initial')
    if original not in labels:
        raise RuntimeError(f'initial value not in externally supplied enum: {original!r}')
    changed = labels[1 - labels.index(original)]
    try:
        if run('save', changed) != changed:
            raise RuntimeError('read-after-Save/Finish mismatch')
        if run('restart') != changed:
            raise RuntimeError('restart persistence mismatch')
    finally:
        if run('restore', original) != original or run('restored-restart') != original:
            raise RuntimeError('restoration mismatch; preserve diagnostic store for inspection')
    print(json.dumps({'result': 'PASS', 'store': str(store), 'original': original,
                      'changed': changed, 'logs': logs}, ensure_ascii=False))


if __name__ == '__main__':
    main()
