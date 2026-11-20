#!/usr/bin/env python3
"""Trusted Docker controller for a manually started, single-use GUI trial worker."""
import argparse
import os
import pathlib
import re
import signal
import subprocess
import sys
import time
import uuid

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))
from external_paths import assets, runtime, test_image, test_library_mounts


def command(session, name):
    external = assets()
    overlay = runtime()
    worker_build = pathlib.Path(os.environ.get('ATOK_WORKER_BUILD_DIR', ROOT / 'build/worker')).expanduser().absolute()
    if worker_build.is_symlink() or not worker_build.is_dir():
        raise RuntimeError('Unsafe or missing selected worker build directory')
    if overlay == external / 'root' or external / 'root' in overlay.parents or overlay == external / 'update' or external / 'update' in overlay.parents:
        raise RuntimeError('Runtime overlaps original product tree')
    mounts = [(worker_build, '/worker'),
              (external / 'root', '/product'),
              (external / 'root/opt/atokx3', '/opt/atokx3'),
              (overlay, '/opt/atokx3/lib/server'),
              (external / 'root/etc/opt/atokx3', '/etc/opt/atokx3'),
              (ROOT / 'tools/probe/passwd', '/etc/passwd')]
    for source, _ in mounts:
        if not source.exists():
            raise RuntimeError(f'Missing prerequisite: {source}')
    runtime_image = os.environ.get('ATOK_PROPERTYAUX_RUNTIME_IMAGE')
    result = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', name,
              '--network=none', '--read-only', '--cap-drop=ALL',
              '--security-opt=no-new-privileges', '--pids-limit=32', '--memory=256m',
              '--user=1000:1000', '--ulimit=core=0', '--env=HOME=/tmp',
              '--tmpfs=/tmp:rw,nosuid,nodev,size=16m',
              '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700']
    for source, target in mounts:
        result += ['--mount', f'type=bind,source={source},target={target},readonly']
    result += test_library_mounts() if not runtime_image else []
    result += ['--mount', f'type=bind,source={session / "ipc"},target=/ipc',
               '--env=LANG=C.UTF-8']
    dicut_optin = os.environ.get('ATOK_DICUT_ALLOW_INITIAL_VIEW') == '1'
    if dicut_optin:
        result += ['--env=ATOK_DICUT_ALLOW_INITIAL_VIEW=1']
    if not dicut_optin and os.environ.get('ATOK_PROPERTYAUX_ALLOW_KANA_SAVE') == '1':
        result += ['--env=ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1']
    if not dicut_optin and os.environ.get('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE') == '1':
        result += ['--env=ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1']
    if os.environ.get('ATOK_IPC_DIAG') == '1':
        result += ['--env=ATOK_IPC_DIAG=1']
    if runtime_image:
        result += ['--entrypoint=/lib/ld-linux.so.2', runtime_image,
                   '--library-path', '/opt/atokx3/lib/server', '/worker/atok-worker',
                   '/product/usr/lib/iiim/le/atokx3/atokx3.so', '/ipc/worker.sock']
    else:
        result += ['--entrypoint=/lib32/ld-linux.so.2', test_image(), '--library-path',
                   '/lib32:/usr/lib32:/opt/atokx3/lib/server', '/worker/atok-worker',
                   '/product/usr/lib/iiim/le/atokx3/atokx3.so', '/ipc/worker.sock']
    return result


def stop_and_verify_worker(name, process):
    """Stop and verify only this session's nonce-derived worker container."""
    subprocess.run(['docker', 'stop', '--time=2', name], timeout=15, check=False)
    try:
        process.wait(timeout=5)
    except subprocess.TimeoutExpired:
        process.terminate()
        process.wait(timeout=5)

    listed = subprocess.run(
        ['docker', 'ps', '--all', '--format', '{{.Names}}'],
        timeout=8, check=True, text=True, capture_output=True)
    if name in listed.stdout.splitlines():
        inspected = subprocess.run(
            ['docker', 'inspect', '--format', '{{.State.Status}}', name],
            timeout=8, check=True, text=True, capture_output=True)
        status = inspected.stdout.strip()
        if status in ('created', 'exited', 'dead'):
            subprocess.run(['docker', 'rm', name], timeout=8, check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            subprocess.run(['docker', 'stop', '--time=2', name],
                           timeout=15, check=False)
        listed = subprocess.run(
            ['docker', 'ps', '--all', '--format', '{{.Names}}'],
            timeout=8, check=True, text=True, capture_output=True)
        if name in listed.stdout.splitlines():
            raise RuntimeError(f'Worker container cleanup is unverified: {name}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('session')
    parser.add_argument('--seconds', type=int, default=1800)
    args = parser.parse_args()
    if os.getuid() != 1000 or not 1 <= args.seconds <= 1800:
        raise RuntimeError('Requires UID 1000 and duration 1..1800 seconds')
    session = pathlib.Path(args.session).resolve(strict=True)
    info = session.stat()
    if (session.parent != pathlib.Path('/tmp/opencode') or
            not re.fullmatch(r'atok-gui-[A-Za-z0-9]{8}', session.name) or
            info.st_uid != 1000 or info.st_mode & 0o077):
        raise RuntimeError('Expected private prepared GUI trial directory')
    ipc = session / 'ipc'
    ipc_info = ipc.lstat()
    if ipc.is_symlink() or not ipc.is_dir() or ipc_info.st_uid != 1000 or ipc_info.st_mode & 0o077:
        raise RuntimeError('Expected private IPC subdirectory')
    # Single-use session: never remove an existing socket or reuse its store.
    with (session / 'worker-started').open('x') as marker:
        marker.write('Single use; prepare a new trial for another worker.\n')
    requested_name = os.environ.get('ATOK_GUI_WORKER_CONTAINER_NAME', '')
    if requested_name:
        prefix = 'atok-gui-worker-'
        suffix = requested_name[len(prefix):] if requested_name.startswith(prefix) else ''
        if len(suffix) != 16 or any(c not in '0123456789abcdef' for c in suffix):
            raise RuntimeError('Unsafe session worker container name')
        name = requested_name
    else:
        name = 'atok-gui-' + uuid.uuid4().hex
    cmd = command(session, name)
    stopping = False

    def stop(_signum, _frame):
        nonlocal stopping
        stopping = True

    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)
    with (session / 'worker.log').open('x') as log:
        process = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
        started = time.monotonic()
        try:
            while not (ipc / 'worker.sock').exists():
                if stopping or process.poll() is not None or time.monotonic() - started > 15:
                    raise RuntimeError('Worker not ready; inspect worker.log and prepare a new trial')
                time.sleep(0.05)
            print(f'READY socket={ipc}/worker.sock', flush=True)
            print('One connection only; max 30 minutes. Ctrl+C stops this worker. No auto restart.', flush=True)
            while not stopping and process.poll() is None and time.monotonic() - started < args.seconds:
                time.sleep(0.2)
            if process.poll() is not None:
                print(f'Worker exited: {process.returncode}; use a new trial for retry.', flush=True)
                if process.returncode:
                    raise RuntimeError('Worker failed; no reconnect or replay performed')
        finally:
            # Stop and verify only our uniquely named container, never a broad selector.
            stop_and_verify_worker(name, process)
    print('Worker stopped. Fresh tmpfs store is discarded; logs retained.', flush=True)


if __name__ == '__main__':
    main()
