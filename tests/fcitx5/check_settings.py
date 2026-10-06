#!/usr/bin/env python3
"""Isolated headless addon broker -> one real worker. No host Fcitx involved."""
import argparse
import os
import pathlib
import subprocess
import sys
import uuid
ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests/ipc'))
from check_worker import worker


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('policy', type=pathlib.Path)
    args = p.parse_args()
    tag = 'broker-' + uuid.uuid4().hex[:12]
    with worker(tag, policy=args.policy) as path:
        command = ['docker', 'run', '--rm', '--pull=never', '--network=none', '--read-only',
                   '--cap-drop=ALL', '--security-opt=no-new-privileges', '--user=1000:1000',
                   '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000', '--env=HOME=/tmp',
                   '--mount', f'type=bind,source={ROOT},target=/work,readonly',
                   '--mount', f'type=bind,source={path.parent},target=/ipc',
                   os.environ.get('ATOK_FCITX_TEST_IMAGE', 'atok-x3-fcitx5:26.04'),
                   '/work/build/fcitx5/test_fcitx_ipc', '--real-settings',
                   '/ipc/worker.sock', '/ipc/manager.sock']
        result = subprocess.run(command, capture_output=True, text=True, timeout=25)
        (ROOT / 'build/ipc' / (tag + '-client.log')).write_text(result.stdout + result.stderr)
        print(result.stdout + result.stderr)
        if result.returncode:
            raise RuntimeError(f'headless broker client exit={result.returncode}')


if __name__ == '__main__':
    main()
