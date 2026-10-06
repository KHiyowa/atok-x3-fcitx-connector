#!/usr/bin/env python3
"""Create an external worker policy from schema; writes require reviewed IDs."""
import argparse
import json
import pathlib
import struct
from schema import validate_schema


def text(value):
    data = value.encode('utf-16-be')
    if not value or '\0' in value or len(data) > 512:
        raise ValueError('invalid policy text')
    return struct.pack('>I', len(data) // 2) + data


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('schema', type=pathlib.Path)
    p.add_argument('output', type=pathlib.Path)
    p.add_argument('--verified-id', action='append', default=[],
                   help='explicitly reviewed codec-2 item ID; no automatic promotion')
    args = p.parse_args()
    root = pathlib.Path(__file__).resolve().parents[2]
    if root == args.output.resolve() or root in args.output.resolve().parents:
        p.error('policy must remain outside repository')
    doc = validate_schema(json.loads(args.schema.read_text()))
    if doc['version'] != 1 or doc.get('provenance') != 'direct-version-pinned-elf':
        p.error('direct version-pinned schema required')
    verified = set(args.verified_id)
    items = [x for x in doc['items'] if x['id'] in verified]
    if len(items) != len(verified) or not items or len(items) > 64:
        p.error('select 1..64 unique verified items')
    output = struct.pack('>II', 1, len(items))
    for item in items:
        if sum(x['section'] == item['section'] and x['key'] == item['key'] for x in doc['items']) != 1:
            p.error('aliased section/key is not approved for writing')
        choices = item['enum']
        if item['codec'] != 2 or item['width'] != 2 or not 1 <= len(choices) <= 6:
            p.error('only reviewed s16 codec-2 enum items are currently supported')
        if len({x['value'] for x in choices}) != len(choices):
            p.error('duplicate enum value')
        output += text(item['section']) + text(item['key']) + struct.pack('>I', len(choices))
        for choice in choices:
            if not -32768 <= choice['value'] <= 32767:
                p.error('enum value exceeds s16')
            output += struct.pack('>i', choice['value']) + text(choice['label'])
    with args.output.open('xb') as f:
        f.write(output)
    print(json.dumps({'group': 1, 'items': [x['id'] for x in items],
                      'warning': 'local explicit policy, not proof of dynamic verification'}))


if __name__ == '__main__':
    main()
