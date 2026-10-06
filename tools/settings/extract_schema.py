#!/usr/bin/env python3
"""Read-only, version-pinned ELF32 schema extractor. No product data bundled."""
import argparse
import hashlib
import json
import pathlib
import struct
from normalize_schema import normalize

SUPPORTED = 'a549526356fea898a6e3b8c3ee8fe6dde6e2ef2c1956c33e3a9ec1013c90912e'


def extract(data):
    digest = hashlib.sha256(data).hexdigest()
    if digest != SUPPORTED:
        raise ValueError('unreviewed product version; refusing known-offset extraction')
    if data[:6] != b'\x7fELF\x01\x01':
        raise ValueError('little-endian ELF32 required')
    offset = struct.unpack_from('<I', data, 32)[0]
    stride, count = struct.unpack_from('<HH', data, 46)
    sections = [struct.unpack_from('<10I', data, offset + i * stride) for i in range(count)]

    def span(address, size):
        for section in sections:
            if section[1] == 1 and section[3] <= address and address + size <= section[3] + section[5]:
                off = section[4] + address - section[3]
                return data[off:off + size]
        raise ValueError('unmapped or out-of-bounds table pointer')

    def string(address):
        if not address:
            return ''
        for section in sections:
            if section[1] == 1 and section[3] <= address < section[3] + section[5]:
                off = section[4] + address - section[3]
                limit = min(off + 4096, section[4] + section[5])
                end = data.find(b'\0', off, limit)
                if end < 0:
                    raise ValueError('unterminated string')
                return data[off:end].decode('utf-8')
        raise ValueError('unmapped string pointer')

    symbols = {}
    for section in sections:
        if section[1] != 11:
            continue
        names_section = sections[section[6]]
        names = data[names_section[4]:names_section[4] + names_section[5]]
        for off in range(section[4], section[4] + section[5], section[9]):
            name, address, size, info, other, index = struct.unpack_from('<IIIBBH', data, off)
            if not index or info & 15 != 1:
                continue
            end = names.find(b'\0', name)
            symbols[names[name:end].decode('ascii')] = (address, size)
    rows, pages = [], []
    prof_tables = 0
    for name, (address, size) in sorted(symbols.items()):
        if name.endswith('ProfItem') or name.endswith('ProfItem2'):
            prof_tables += 1
            if size % 108:
                raise ValueError('profile stride mismatch')
            blob = span(address, size)
            for i in range(size // 108):
                fields = struct.unpack_from('<27I', blob, i * 108)
                row = dict(table=name, index=str(i), item_id=hex(fields[0]),
                           cat_mask=hex(fields[1]), buf_off=str(fields[2]), width=str(fields[3]),
                           section=string(fields[4]), key=string(fields[5]), codec=str(fields[6]),
                           enum_cnt=str(fields[7]), min=str(fields[8]), max=str(fields[9]))
                row.update({f'default_{x}': str(fields[10 + j]) for j, x in enumerate('abcd')})
                row.update({f'val{j}': hex(fields[14 + j]) for j in range(6)})
                row.update({f'label{j}': string(fields[21 + j]) for j in range(6)})
                rows.append(row)
        elif name.endswith('_MainGtkTable'):
            if size % 288:
                raise ValueError('widget stride mismatch')
            blob, widgets = span(address, size), []
            for i in range(size // 288):
                fields = struct.unpack_from('<6I', blob, i * 288)
                if fields[1] == 0xffffffff:
                    if i != size // 288 - 1:
                        raise ValueError('unexpected widget terminator')
                    break
                if fields[0] >= size // 288 - 1:
                    raise ValueError(f'invalid widget parent: {name}:{i}')
                widgets.append(dict(row=i, parent=fields[0], widget_class=fields[1],
                                    control_id=fields[2], radio_group=fields[3],
                                    label=string(fields[4]), flags=fields[5]))
            else:
                raise ValueError('missing widget terminator')
            pages.append(dict(id=name, widgets=widgets, binding='not-imported'))
    result = normalize(rows, digest)
    result.update(provenance='direct-version-pinned-elf', pages=pages,
                  inventory=dict(profile_tables=prof_tables, profile_rows=len(rows),
                                 pages=len(pages), widgets=sum(len(x['widgets']) for x in pages)))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf', type=pathlib.Path)
    parser.add_argument('output', type=pathlib.Path)
    args = parser.parse_args()
    root = pathlib.Path(__file__).resolve().parents[2]
    if args.output.resolve() == root or root in args.output.resolve().parents:
        parser.error('product schema must be written outside repository')
    result = extract(args.elf.read_bytes())
    with args.output.open('x', encoding='utf-8') as target:
        json.dump(result, target, ensure_ascii=False, indent=2)
    print(json.dumps(result['inventory']))


if __name__ == '__main__':
    main()
