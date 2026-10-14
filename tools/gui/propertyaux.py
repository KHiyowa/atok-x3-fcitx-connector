#!/usr/bin/env python3
"""Plan and launch an isolated native GTK2 PropertyAux GUI trial."""
import argparse
import os
import pathlib
import re
import signal
import socket
import subprocess
import sys
import uuid

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))
from external_paths import assets


def command(session, name, display, xauthority):
    """Return a deterministic Docker argv; filesystem checks belong to main()."""
    external = pathlib.Path(assets())
    session = pathlib.Path(session)
    authority = pathlib.Path(xauthority)
    if not re.fullmatch(r':[0-9]+(?:\.[0-9]+)?', display):
        raise ValueError('DISPLAY must be a local X display such as :0 or :1.0')
    number = display[1:].split('.', 1)[0]
    x_socket = pathlib.Path('/tmp/.X11-unix') / ('X' + number)
    bridge = ROOT / 'build/propertyaux'
    product_executable = '/opt/atokx3/lib/client/xaux/PropertyAux'
    image = os.environ.get('ATOK_PROPERTYAUX_RUNTIME_IMAGE', 'atok-propertyaux-runtime:trixie')
    # The launcher consumes the genuine product executable through its existing
    # installation path; the bridge itself is supplied by this build only.
    argv = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', name,
            '--network=none', '--read-only', '--cap-drop=ALL',
            '--security-opt=no-new-privileges', '--pids-limit=32', '--memory=512m',
            '--user=1000:1000', '--ulimit=core=0', '--env=HOME=/tmp/home',
            '--env=LANG=C.UTF-8', '--hostname', socket.gethostname(),
            '--env', f'DISPLAY={display}',
            '--env', 'XAUTHORITY=/run/propertyaux/Xauthority',
            '--env', 'ATOK_AUX_SOCKET=/ipc/aux.sock',
            '--env', 'DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/propertyaux-no-session-bus',
            '--env', 'LD_LIBRARY_PATH=/bridge:/opt/atokx3/lib/client:/legacy/usr/lib/i386-linux-gnu:/legacy/usr/lib:/product/usr/lib',
            '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000',
            '--tmpfs=/tmp/home:rw,nosuid,nodev,size=8m,uid=1000,gid=1000',
            '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000']
    for source, target in ((external / 'root/opt/atokx3', '/opt/atokx3'),
                           (external / 'root/etc/opt/atokx3', '/etc/opt/atokx3'),
                           (external / 'root', '/product'),
                           (bridge, '/bridge'),
                           (session / 'ipc', '/ipc'),
                           (authority, '/run/propertyaux/Xauthority'),
                           (x_socket, str(x_socket))):
        argv += ['--mount', f'type=bind,source={source},target={target},readonly']
    argv += ['--entrypoint=/bridge/propertyaux-launcher', image,
             '/bin/bash', '-c',
             f"export LD_PRELOAD=/bridge/libiiimcf.so.3; exec -a jp.co.justsystem.atokx3.PropertyAux {product_executable}"]
    return argv


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('session', type=pathlib.Path)
    p.add_argument('display')
    p.add_argument('xauthority', type=pathlib.Path)
    p.add_argument('--dry-run', action='store_true')
    a = p.parse_args()
    if os.getuid() != 1000:
        raise RuntimeError('PropertyAux trial requires host UID 1000; do not remap the worker UID')
    session = a.session.resolve(strict=True)
    ipc = session / 'ipc'
    if session.parent != pathlib.Path('/tmp/opencode') or not session.name.startswith('atok-gui-'):
        raise RuntimeError('Expected a private prepared GUI trial directory')
    st = session.stat()
    ist = ipc.lstat()
    if st.st_uid != 1000 or st.st_mode & 0o077 or ipc.is_symlink() or not ipc.is_dir() or ist.st_uid != 1000 or ist.st_mode & 0o077:
        raise RuntimeError('Expected UID 1000 private session and IPC directory')
    socket_info = (ipc / 'aux.sock').lstat()
    if not (ipc / 'aux.sock').is_socket() or socket_info.st_uid != 1000 or socket_info.st_mode & 0o777 != 0o600:
        raise RuntimeError('Prepared Fcitx5 AUX service socket ipc/aux.sock is required')
    if a.xauthority.is_symlink():
        raise RuntimeError('Xauthority path must not be a symlink')
    auth = a.xauthority.resolve(strict=True)
    ast = auth.stat()
    if not auth.is_file() or not os.access(auth, os.R_OK) or ast.st_uid != 1000:
        raise RuntimeError('Xauthority must be a readable regular file owned by UID 1000')
    number = re.fullmatch(r':([0-9]+)(?:\.[0-9]+)?', a.display)
    if not number:
        raise RuntimeError('DISPLAY must be a local X display such as :0 or :1.0')
    xsock = pathlib.Path('/tmp/.X11-unix') / ('X' + number.group(1))
    if not xsock.is_socket():
        raise RuntimeError(f'Local X socket is unavailable: {xsock}')
    product = assets()
    paths = [product / 'root/opt/atokx3', product / 'root/etc/opt/atokx3',
             product / 'root/usr/lib/iiim/le/atokx3',
             product / 'root/opt/atokx3/lib/client/xaux/PropertyAux',
             ROOT / 'build/propertyaux/propertyaux-launcher',
             ROOT / 'build/propertyaux/libiiimcf.so.3', ROOT / 'build/propertyaux/libiiimp.so.1']
    if any(not path.exists() for path in paths):
        raise RuntimeError('Missing product/runtime prerequisites; prepare the isolated trial first')
    if (session / 'propertyaux-started').exists() or (session / 'propertyaux.log').exists():
        raise RuntimeError('PropertyAux trial output already exists; preserve it and prepare a new session')
    name = 'atok-propertyaux-' + uuid.uuid4().hex
    cmd = command(session, name, a.display, auth)
    if a.dry_run:
        print(subprocess.list2cmdline(cmd))
        return
    with (session / 'propertyaux-started').open('x') as marker:
        marker.write('Single use GUI trial\n')
    with (session / 'propertyaux.log').open('x') as log:
        proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
        print('PropertyAux GUI only. Do not Save. Ctrl+C closes only this GUI container.', flush=True)
        def stop_gui(_signum, _frame):
            raise KeyboardInterrupt
        signal.signal(signal.SIGTERM, stop_gui)
        try:
            proc.wait()
        except KeyboardInterrupt:
            subprocess.run(['docker', 'stop', '--time=2', name], check=False, timeout=15)
            proc.wait()


if __name__ == '__main__':
    main()
