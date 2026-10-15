#!/usr/bin/env python3
"""Real Engine/AuxService kana save test, with no GUI or existing store."""
import argparse
import os
import pathlib
import subprocess
import sys
import tempfile
import time
import uuid

ROOT=pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools/probe'))
from external_paths import assets, runtime, test_image, test_library_mounts


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--worker-binary',type=pathlib.Path,required=True)
    parser.add_argument('--client-binary',type=pathlib.Path,required=True)
    parser.add_argument('--inactive',action='store_true')
    parser.add_argument('--native',action='store_true',help='exercise the separate native Save operation/policy')
    args=parser.parse_args()
    if os.getuid()!=1000:
        raise RuntimeError('Isolated fixtures require UID 1000')
    worker_binary='/work/'+str(args.worker_binary.resolve().relative_to(ROOT))
    client_binary='/work/'+str(args.client_binary.resolve().relative_to(ROOT))
    external=assets()
    output=ROOT/'build'/(('native-save-e2e-' if args.native else 'kana-save-e2e-')+uuid.uuid4().hex[:12])
    output.mkdir(mode=0o700)
    pathlib.Path('/tmp/opencode').mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='atok-kana-e2e-',dir='/tmp/opencode') as directory:
        directory=pathlib.Path(directory)
        socket=directory/'worker.sock'
        command=['docker','run','--rm','--init','--pull=never','--network=none','--read-only',
                 '--cap-drop=ALL','--security-opt=no-new-privileges','--pids-limit=32','--memory=256m',
                  '--user=1000:1000','--ulimit=core=0','--ulimit=cpu=30','--env=HOME=/tmp',
                  '--env=ATOK_IPC_DIAG=1',
                  '--tmpfs=/tmp:rw,nosuid,nodev,size=16m',
                  '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700']
        command+=['--env=ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1' if args.native else
                  '--env=ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1']
        for source,target in ((ROOT,'/work'),(external/'root','/product'),
                              (external/'root/opt/atokx3','/opt/atokx3'),
                              (runtime(),'/opt/atokx3/lib/server'),
                              (external/'root/etc/opt/atokx3','/etc/opt/atokx3'),
                              (ROOT/'tools/probe/passwd','/etc/passwd')):
            command+=['--mount',f'type=bind,source={source},target={target},readonly']
        command+=test_library_mounts()
        command+=['--mount',f'type=bind,source={directory},target=/ipc',
                  '--entrypoint=/lib32/ld-linux.so.2',test_image(),
                  '--library-path','/lib32:/usr/lib32:/opt/atokx3/lib/server',worker_binary,
                  '/product/usr/lib/iiim/le/atokx3/atokx3.so','/ipc/worker.sock']
        with (output/'worker.log').open('x') as worker_log:
            process=subprocess.Popen(command,stdout=worker_log,stderr=subprocess.STDOUT)
            try:
                deadline=time.monotonic()+15
                while not socket.exists():
                    if process.poll() is not None or time.monotonic()>deadline:
                        raise RuntimeError(f'Worker unavailable; logs: {output}')
                    time.sleep(0.02)
                client=['docker','run','--rm','--init','--pull=never','--network=none','--read-only',
                        '--cap-drop=ALL','--security-opt=no-new-privileges','--pids-limit=32',
                        '--memory=256m','--user=1000:1000','--ulimit=core=0',
                        '--env=HOME=/tmp','--env=ATOK_IPC_DIAG=1',
                        '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000',
                        '--mount',f'type=bind,source={ROOT},target=/work,readonly',
                        '--mount',f'type=bind,source={directory},target=/ipc,readonly',
                        os.environ.get('ATOK_FCITX_TEST_IMAGE','atok-x3-fcitx5:resolute'),
                         client_binary,
                         ('--real-native-save-inactive' if args.inactive else '--real-native-save') if args.native else
                         ('--real-kana-save-inactive' if args.inactive else '--real-kana-save'),
                         '/ipc/worker.sock']
                with (output/'client.log').open('x') as client_log:
                    result=subprocess.run(client,stdout=client_log,stderr=subprocess.STDOUT,timeout=30)
                print((output/'client.log').read_text(),end='')
                if result.returncode:
                    raise RuntimeError(f'Engine/AuxService test exit={result.returncode}; logs: {output}')
                if process.wait(timeout=20)!=0:
                    raise RuntimeError(f'Worker exit failure; logs: {output}')
                print(f'PASS fresh store Engine/AuxService {"native " if args.native else "kana "}save; evidence: {output}')
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=10)


if __name__=='__main__':
    main()
