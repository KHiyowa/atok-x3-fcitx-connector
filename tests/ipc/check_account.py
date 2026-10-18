#!/usr/bin/env python3
"""Real LE regression: a non-probe NSS account, fresh private native stores.

Run inside an offline container with product mounts read-only. No real home
store is opened. Unlike the historical fixture, /etc/passwd must lack probe.
"""
import argparse
import os
import pathlib
import pwd
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / 'tools'))
from ipc_client import Client, CREATE, FOCUS, KEY, DESTROY, STOP, integers
from check_worker import aux_request
from check_kana_save import response
from check_dicset_compat import get


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary', required=True)
    parser.add_argument('--le', required=True)
    args = parser.parse_args()
    name = pwd.getpwuid(os.geteuid()).pw_name
    assert name != 'probe', name
    try:
        pwd.getpwnam('probe')
    except KeyError:
        pass
    else:
        raise AssertionError('regression requires no probe account')
    for gui in (False, True):
        with tempfile.TemporaryDirectory(prefix='account-', dir='/tmp/opencode') as scratch:
            root = pathlib.Path(scratch)
            store = root / 'store'
            store.mkdir(mode=0o700)
            sock = root / 'worker.sock'
            command = [args.worker_binary, args.le, str(sock), '--native-store', str(store)]
            if gui:
                command.append('--native-gui')
            env = dict(os.environ, USER='probe', LOGNAME='probe',
                       ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE='1')
            with subprocess.Popen(command, env=env) as process:
                try:
                    deadline = time.monotonic() + 10
                    while not sock.exists():
                        assert process.poll() is None, process.returncode
                        assert time.monotonic() < deadline, 'socket timeout'
                        time.sleep(0.02)
                    client = Client(sock)
                    client.request(CREATE, 1)
                    client.request(FOCUS, 1, integers(1))
                    events = client.request(KEY, 1, integers(65, 97, 0))
                    assert client.states[1]['preedit'] == 'あ', client.states
                    events = client.request(KEY, 1, integers(10, 10, 0))
                    assert any(e == (102, 1, 'あ') for e in events), events
                    if gui:
                        client.request(15, 2)
                        section, mode = '入力・変換', '漢字入力モード'
                        save = aux_request([5, 5, 0x04200004, 30, 2],
                                           [section, mode, 'カナ漢', 'account-fixture', 'value'])
                        response(client.request(11, 2, save), 2, 0x04200004, 30)
                        response(client.request(11, 2, aux_request([4, 0, 0x0420000a, 0])),
                                 2, 0x0420000a, 0)
                        _, texts = get(client, 2, [5, 3, 0x04200003, 1, 2],
                                       [section, mode, 'account-fixture'])
                        assert texts == [section, mode, 'カナ漢', 'account-fixture', 'value'], texts
                        client.request(DESTROY, 2)
                    assert (store / 'users' / name / 'atokx3.aen').is_file()
                    assert not (store / 'users' / 'probe').exists()
                    client.request(DESTROY, 1)
                    client.request(STOP)
                    client.close()
                    assert process.wait(timeout=10) == 0
                finally:
                    if process.poll() is None:
                        process.kill()
                        process.wait()
    print('PASS non-probe account: input/commit, native GUI Save/readback, account store')


if __name__ == '__main__':
    main()
