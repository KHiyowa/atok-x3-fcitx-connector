#!/usr/bin/env python3
"""Normalize externally extracted ProfItem CSV; never embed product data."""
import argparse
import csv
import hashlib
import json
import pathlib
from schema import validate_schema


def normalize(rows, digest):
    items, excluded, identities = [], [], set()
    for row in rows:
        identity = f"{row['table']}:{int(row['index'])}"
        if identity in identities:
            raise ValueError(f"duplicate item: {identity}")
        identities.add(identity)
        section, key = row['section'], row['key']
        if not section or not key:
            excluded.append({'id': identity, 'reason': 'sectionless-or-terminator'})
            continue
        codec = int(row['codec'])
        count = int(row['enum_cnt'])
        enum = []
        if codec in (2, 10):
            if not 0 <= count <= 6:
                raise ValueError(f"invalid enum count: {identity}")
            for i in range(count):
                value = int(row[f'val{i}'], 0)
                if value >= 0x80000000:
                    value -= 0x100000000
                enum.append({'value': value, 'label': row[f'label{i}']})
        items.append({
            'id': identity, 'section': section, 'key': key,
            'codec': codec, 'width': int(row['width']),
            'category': int(row['cat_mask'], 0), 'field_offset': int(row['buf_off']),
            'min': int(row['min']), 'max': int(row['max']), 'enum': enum,
            'default_candidates': [int(row[f'default_{x}']) for x in 'abcd'],
            'verification': 'static-only', 'writable': False,
            'reason': 'wire-codec-and-dependencies-not-dynamically-verified',
        })
    for item in items:
        item['wire_identity_ambiguous'] = sum(x['section'] == item['section'] and x['key'] == item['key']
                                               for x in items) != 1
    return validate_schema({'version': 1, 'source_sha256': digest, 'generator': 'normalize-schema-v1',
                            'items': items, 'excluded': excluded})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('csv', type=pathlib.Path)
    parser.add_argument('elf', type=pathlib.Path)
    parser.add_argument('output', type=pathlib.Path)
    args = parser.parse_args()
    root = pathlib.Path(__file__).resolve().parents[2]
    output = args.output.resolve()
    if output == root or root in output.parents:
        parser.error('product-derived schema output must be outside repository')
    digest = hashlib.sha256(args.elf.read_bytes()).hexdigest()
    with args.csv.open(newline='', encoding='utf-8') as source:
        result = normalize(csv.DictReader(source), digest)
    # CSV provenance is not proved by this hash: it records the supplied ELF.
    result['provenance'] = 'external-csv; extractor/hash association requires review'
    with output.open('x', encoding='utf-8') as target:
        json.dump(result, target, ensure_ascii=False, indent=2)
    print(f"items={len(result['items'])} excluded={len(result['excluded'])}")


if __name__ == '__main__':
    main()
