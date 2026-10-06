#!/usr/bin/env python3
"""Record and locate the schema/policy pair from a successful Docker check."""
import argparse
import hashlib
import json
import os
import pathlib
import sys
import tempfile


def fingerprints(base, directory):
    base = pathlib.Path(base).resolve()
    directory = pathlib.Path(directory)
    if (directory.is_symlink() or directory.resolve().parent != base or
            not directory.name.startswith('check-') or not directory.is_dir()):
        raise ValueError('settings output must be a check-* directory directly under connector-settings')
    hashes = {}
    for name in ('schema.json', 'policy.bin'):
        path = directory / name
        if path.is_symlink() or not path.is_file():
            raise ValueError('missing or unsafe settings file: ' + str(path))
        hashes[name] = hashlib.sha256(path.read_bytes()).hexdigest()
    return hashes


def record(external, directory):
    base = pathlib.Path(external).resolve() / 'connector-settings'
    hashes = fingerprints(base, directory)
    data = dict(version=1, directory=pathlib.Path(directory).name, sha256=hashes)
    # Replace only our generated pointer, never previous output directories.
    fd, temporary = tempfile.mkstemp(prefix='.last-successful-', dir=base)
    try:
        with os.fdopen(fd, 'w') as file:
            json.dump(data, file); file.write('\n')
        os.replace(temporary, base / 'last-successful.json')
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def resolve(external):
    base = pathlib.Path(external).resolve() / 'connector-settings'
    pointer = base / 'last-successful.json'
    if pointer.is_symlink():
        raise ValueError('settings success record must not be a symlink')
    data = json.loads(pointer.read_text())
    name = data['directory']
    if data['version'] != 1 or not isinstance(name, str) or pathlib.Path(name).name != name:
        raise ValueError('invalid settings success record')
    directory = base / name
    if fingerprints(base, directory) != data['sha256']:
        raise ValueError('verified settings files changed; repeat the Docker check')
    return directory


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('operation', choices=('record', 'resolve'))
    parser.add_argument('external', type=pathlib.Path)
    parser.add_argument('directory', nargs='?', type=pathlib.Path)
    args = parser.parse_args()
    try:
        if args.operation == 'record':
            if args.directory is None:
                parser.error('record requires an output directory')
            record(args.external, args.directory)
        else:
            print(resolve(args.external))
    except (OSError, ValueError, KeyError, TypeError) as error:
        print('No usable successful settings check: ' + str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
