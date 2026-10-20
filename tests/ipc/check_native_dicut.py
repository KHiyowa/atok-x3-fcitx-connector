#!/usr/bin/env python3
"""Native DicUT capability regression over the real 32bit LE.

Two invocation modes:

* Docker-orchestrated (default): pass only ``--worker-binary``. This host-side
  script drives ``check_worker.worker`` so the real LE runs inside the isolated
  product-read-only container with a private fresh ``--native-store``.
* Direct in-container: additionally pass ``--le``. The worker is launched
  directly (``check_account.py`` style) so the same regression can run where a
  non-probe NSS account fixture is required.
"""
import argparse
import contextlib
import os
from pathlib import Path
import pwd
import subprocess
import tempfile
import time
import uuid

from check_worker import worker, Client, CREATE, DESTROY, STOP, aux_request
from check_dicut_negotiate import payload, decode

CREATE_NATIVE_DICUT = 16
FIXTURE_PASSWD = Path(__file__).resolve().parents[2] / 'tools/probe/passwd'


def fixture_identity(uid=1000):
    """NSS account the container reports through the mounted passwd fixture.

    The Docker worker mounts ``tools/probe/passwd`` at ``/etc/passwd``; the
    expected reply identity is that fixture account, never the host's own
    ``getpwuid`` name.
    """
    for line in FIXTURE_PASSWD.read_text().splitlines():
        fields = line.split(':')
        if len(fields) >= 3 and fields[2].isdigit() and int(fields[2]) == uid:
            return fields[0]
    raise AssertionError(f'no fixture NSS account for uid {uid} in {FIXTURE_PASSWD}')


@contextlib.contextmanager
def docker_worker(worker_binary, store, capability):
    label = 'native-dicut-' + uuid.uuid4().hex[:12]
    with worker(label, worker_binary=worker_binary, store=store, native_store=True,
                native_gui=True, native_dicut=capability, allow_dicut_initial_view=True,
                allow_native_save=True) as path:
        yield path


@contextlib.contextmanager
def direct_worker(worker_binary, le, directory, capability):
    root = Path(directory)
    store = root / 'store'
    store.mkdir(mode=0o700)
    endpoint = root / 'worker.sock'
    command = [str(worker_binary), str(le), str(endpoint),
               '--native-store', str(store), '--native-gui']
    if capability:
        command.append('--native-dicut')
    env = dict(os.environ, ATOK_DICUT_ALLOW_INITIAL_VIEW='1',
               ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE='1')
    with subprocess.Popen(command, env=env) as process:
        try:
            deadline = time.monotonic() + 10
            while not endpoint.exists():
                assert process.poll() is None, process.returncode
                assert time.monotonic() < deadline, 'native DicUT socket timeout'
                time.sleep(.02)
            yield endpoint
            assert process.wait(timeout=10) == 0
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


def exercise(path, capability, identity):
    client = Client(path)
    try:
        client.request(CREATE, 1)
        # Neither the environment opt-in nor the settings capability may grant
        # the historical fresh DicUT role on the native store.
        client.request(12, 2, expected_error=3)
        client.request(CREATE_NATIVE_DICUT, 2, expected_error=0 if capability else 3)
        if capability:
            # Tool-role isolation: PropertyAux Save and key input cannot be
            # borrowed by a native dictionary session.
            client.request(11, 2, aux_request([4, 0, 0x0420000a, 0]), expected_error=3)
            client.request(2, 2, b'\0\0\0\1', expected_error=3)
            client.request(13, 1, aux_request([4, 0, 0x05200001, 0]), expected_error=3)
            client.request(13, 2, aux_request([4, 0, 0x04200003, 0]), expected_error=3)
            client.request(14, 2, aux_request([4, 0, 0x04200003, 0]), expected_error=3)
            client.request(13, 2, payload(5, [4, 0, 0x04200003, 0]), expected_error=3)
            client.request(14, 2, payload(5, [4, 0, 0x04200003, 0]), expected_error=3)
            # A real negotiate round-trip on the native dictionary route must
            # answer exactly once with the actual NSS account of the worker.
            events = client.request(13, 2, payload(5, [7, 0, 0xff200000, 17, 0, 0x11006, 1]))
            replies = [data for kind, sid, data in events if kind == 106 and sid == 2]
            assert len(replies) == 1, events
            index, values, strings = decode(replies[0])
            assert index == 5 and values[:5] == (7, 2, 0xff300000, 17, 0), values
            assert strings[1] == identity, strings
            client.request(DESTROY, 2)
        client.request(DESTROY, 1)
        client.request(STOP)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary', required=True)
    parser.add_argument('--le', help='run the worker directly against this real LE '
                                     'instead of the Docker-orchestrated native store')
    args = parser.parse_args()
    if args.le:
        identity = pwd.getpwuid(os.geteuid()).pw_name
    else:
        identity = fixture_identity()
    for capability in (False, True):
        with tempfile.TemporaryDirectory(prefix='native-dicut-',
                                         dir='/tmp/opencode') as directory:
            store = Path(directory) / 'store'
            if args.le:
                context = direct_worker(args.worker_binary, args.le, directory, capability)
            else:
                store.mkdir(mode=0o700)
                context = docker_worker(args.worker_binary, store, capability)
            with context as path:
                exercise(path, capability, identity)
    mode = 'direct' if args.le else 'docker'
    print(f'PASS native DicUT explicit capability [{mode} mode], legacy role rejection, '
          f'negotiate NSS identity ({identity}) and cross-tool isolation')


if __name__ == '__main__':
    main()
