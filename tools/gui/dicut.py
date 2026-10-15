#!/usr/bin/env python3
"""Launch genuine DicUTAux in a fresh-store, read-only product container."""
import argparse
import contextlib
import fcntl
import hashlib
import os
import pathlib
import re
import socket
import stat
import contextlib
import fcntl
import uuid
import subprocess
import sys
import uuid

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))
from external_paths import assets


def process_identity(pid):
    try:
        status = pathlib.Path(f'/proc/{pid}/status').read_text()
        uid = int(re.search(r'^Uid:\s+(\d+)', status, re.M).group(1))
        raw = pathlib.Path(f'/proc/{pid}/stat').read_text()
        return uid, raw[raw.rfind(')') + 2:].split()[19]
    except (OSError, ValueError, AttributeError, IndexError):
        return None


def owner_alive(pid, identity):
    return identity is not None and process_identity(pid) == identity


@contextlib.contextmanager
def menu_output(session):
    parent = pathlib.Path(session) / 'dicut-menu'
    try:
        parent.mkdir(mode=0o700)
    except FileExistsError:
        pass
    st = parent.lstat()
    if stat.S_ISLNK(st.st_mode) or not stat.S_ISDIR(st.st_mode) or st.st_uid != os.getuid() or st.st_mode & 0o077:
        raise RuntimeError('Unsafe DicUT menu output directory')
    try:
        fd = os.open(parent / 'launch.lock', os.O_CREAT | os.O_RDWR | getattr(os, 'O_NOFOLLOW', 0), 0o600)
    except OSError as exc:
        raise RuntimeError('Unsafe DicUT menu launch lock') from exc
    try:
        lock_stat = os.fstat(fd)
        if not stat.S_ISREG(lock_stat.st_mode) or lock_stat.st_uid != os.getuid() or lock_stat.st_mode & 0o077:
            raise RuntimeError('Unsafe DicUT menu launch lock')
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as exc:
            raise RuntimeError('DicUT menu launch already active') from exc
        launch = parent / ('launch-' + uuid.uuid4().hex)
        launch.mkdir(mode=0o700)
        yield launch
    finally:
        os.close(fd)


def wait_gui(process, container, owner_pid=None, owner_identity=None):
    try:
        if owner_pid is None:
            process.wait()
            return
        while True:
            try:
                process.wait(timeout=0.5)
                return
            except subprocess.TimeoutExpired:
                if not owner_alive(owner_pid, owner_identity):
                    subprocess.run(['docker', 'stop', '--time=2', container], check=False, timeout=15)
                    process.wait()
                    return
    except KeyboardInterrupt:
        subprocess.run(['docker', 'stop', '--time=2', container], check=False, timeout=15)
        process.wait()


def command(session, name, display, xauth, trace_startup=False):
    if os.environ.get('ATOK_DICUT_ALLOW_INITIAL_VIEW') != '1':
        raise RuntimeError('DicUT initial view requires ATOK_DICUT_ALLOW_INITIAL_VIEW=1')
    if not re.fullmatch(r':[0-9]+(?:\.[0-9]+)?', display):
        raise ValueError('DISPLAY must be a local X display such as :0 or :1.0')
    session = pathlib.Path(session).expanduser().absolute()
    authority = pathlib.Path(xauth).expanduser().absolute()
    selected = pathlib.Path(os.environ.get('ATOK_DICUT_BUILD_DIR',
                           pathlib.Path(os.environ.get('ATOK_DICUT_STAGE', ROOT / 'build/dicut-xim-check-ready-20261015-01')) / 'propertyaux')).expanduser().absolute()
    if selected.is_symlink() or selected == ROOT / 'build':
        raise ValueError('Unsafe selected DicUT bridge build directory')
    external = pathlib.Path(assets())
    number = display[1:].split('.', 1)[0]
    x_socket = pathlib.Path('/tmp/.X11-unix') / ('X' + number)
    executable = '/opt/atokx3/lib/client/xaux/DicUTAux'
    image = os.environ.get('ATOK_DICUT_RUNTIME_IMAGE',
                           'atok-dicut-runtime:trixie-diagnostic' if trace_startup else 'atok-propertyaux-runtime:trixie')
    argv = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', name,
            '--network=none', '--read-only', '--cap-drop=ALL',
            '--security-opt=no-new-privileges', '--pids-limit=32', '--memory=512m',
            '--user=1000:1000', '--ulimit=core=0', '--env=HOME=/tmp/home',
            '--env', 'XDG_CONFIG_HOME=/tmp/home/.config',
            '--env', 'XDG_CACHE_HOME=/tmp/home/.cache',
            '--env', 'XDG_DATA_HOME=/tmp/home/.local/share',
            '--env', 'XDG_RUNTIME_DIR=/tmp/runtime',
            '--env', 'LANG=C.UTF-8', '--env', 'GTK_IM_MODULE=xim',
            '--env', 'XMODIFIERS=@im=fcitx', '--env', f'DISPLAY={display}',
            '--env', 'XAUTHORITY=/run/dicut/Xauthority',
            '--env', 'ATOK_AUX_SOCKET=/ipc/aux.sock',
            '--env', 'DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dicut-no-session-bus',
            '--env', 'ATOK_DICUT_ALLOW_INITIAL_VIEW=1', '--env', 'ATOK_AUX_TOOL=DicUTAux',
            '--env', 'LD_LIBRARY_PATH=/bridge:/opt/atokx3/lib/client:/legacy/usr/lib/i386-linux-gnu:/legacy/usr/lib:/product/usr/lib',
            '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000',
            '--tmpfs=/tmp/home:rw,nosuid,nodev,size=8m,uid=1000,gid=1000',
            '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700']
    for source, target in ((external / 'root/opt/atokx3', '/opt/atokx3'),
                           (external / 'root/etc/opt/atokx3', '/etc/opt/atokx3'),
                           (external / 'root', '/product'), (selected, '/bridge'),
                           (session / 'ipc', '/ipc'), (authority, '/run/dicut/Xauthority'),
                           (x_socket, str(x_socket))):
        argv += ['--mount', f'type=bind,source={source},target={target},readonly']
    if trace_startup or os.environ.get('ATOK_IPC_DIAG') == '1':
        argv += ['--env', 'ATOK_IPC_DIAG=1']
    bootstrap = ('set -eu; umask 077; mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$XDG_DATA_HOME" "$XDG_RUNTIME_DIR"; '
                 'chmod 700 "$XDG_RUNTIME_DIR"; '
                 f'printf "DICUT_RUNTIME phase=exec executable=%s DISPLAY=%s GTK_IM_MODULE=%s XMODIFIERS=%s\\n" "{executable}" "$DISPLAY" "$GTK_IM_MODULE" "$XMODIFIERS" >&2; '
                 f'export LD_PRELOAD=/bridge/libiiimcf.so.3; exec -a jp.co.justsystem.atokx3.DicUTAux {executable}')
    if trace_startup:
        syscalls = ('socket,socketpair,connect,poll,ppoll,select,pselect6,open,openat,close,fcntl,access,stat,lstat,fstat,newfstatat,read,write,readv,writev,recvfrom,sendto,recvmsg,sendmsg')
        raw = 'read,write,readv,writev,recvfrom,sendto,recvmsg,sendmsg'
        argv += ['--mount', f'type=bind,source={ROOT / "tools/gui/dicut-startup-diagnostics.sh"},target=/dicut-startup-diagnostics.sh,readonly',
                 '--entrypoint=/bridge/propertyaux-launcher', image,
                 '/bin/bash', '-c', 'exec /bin/bash /dicut-startup-diagnostics.sh "$@"',
                 '--', '/usr/bin/strace', '-f', '-tt', '-o', '/dev/stderr', '-e', 'trace=' + syscalls,
                 '-e', 'raw=' + raw, '/bin/bash', '-c', bootstrap]
    else:
        argv += ['--entrypoint=/bridge/propertyaux-launcher', image, '/bin/bash', '-c', bootstrap]
    return argv


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('session', type=pathlib.Path, help='fresh path returned by tools/gui/prepare.sh')
    parser.add_argument('display', help='local X display, e.g. :0')
    parser.add_argument('xauthority', type=pathlib.Path, help='readable UID-owned Xauthority file')
    parser.add_argument('--dry-run', action='store_true')
    parser.add_argument('--trace-startup', action='store_true', help='opt in to metadata-only startup tracing')
    parser.add_argument('--from-menu', action='store_true')
    parser.add_argument('--owner-pid', type=int)
    args = parser.parse_args()
    if os.getuid() != 1000:
        raise RuntimeError('DicUT trial requires host UID 1000; do not remap container identity')
    session = args.session.expanduser().resolve(strict=True)
    owner_identity = None
    if args.from_menu:
        if not args.owner_pid:
            raise RuntimeError('Menu launch requires --owner-pid')
        owner_identity = process_identity(args.owner_pid)
        if not owner_identity or owner_identity[0] != 1000:
            raise RuntimeError('Menu owner must be a live UID 1000 process')
    elif args.owner_pid is not None:
        raise RuntimeError('--owner-pid requires --from-menu')
    ipc = session / 'ipc'
    if session.parent != pathlib.Path('/tmp/opencode') or not session.name.startswith('atok-gui-'):
        raise RuntimeError('Expected a private fresh trial from tools/gui/prepare.sh')
    st, ist = session.stat(), ipc.lstat()
    if (st.st_uid != 1000 or st.st_mode & 0o077 or ipc.is_symlink() or not ipc.is_dir()
            or ist.st_uid != 1000 or ist.st_mode & 0o077):
        raise RuntimeError('Trial and ipc directory must be real UID 1000 private directories')
    sock = ipc / 'aux.sock'
    try:
        ss = sock.lstat()
    except FileNotFoundError as exc:
        raise RuntimeError('Missing ipc/aux.sock; start the isolated Fcitx5 AuxService trial first') from exc
    if not stat.S_ISSOCK(ss.st_mode) or ss.st_uid != 1000 or stat.S_IMODE(ss.st_mode) != 0o600:
        raise RuntimeError('Unsafe ipc/aux.sock')
    if args.xauthority.is_symlink():
        raise RuntimeError('Xauthority must not be a symlink')
    authority = args.xauthority.expanduser().resolve(strict=True)
    ast = authority.stat()
    if not stat.S_ISREG(ast.st_mode) or ast.st_uid != 1000 or not os.access(authority, os.R_OK):
        raise RuntimeError('Xauthority must be readable regular file owned by UID 1000')
    match = re.fullmatch(r':([0-9]+)(?:\.[0-9]+)?', args.display)
    if not match:
        raise ValueError('DISPLAY must be a local X display such as :0 or :1.0')
    xsock = pathlib.Path('/tmp/.X11-unix') / ('X' + match.group(1))
    if not xsock.is_socket():
        raise RuntimeError(f'Local X socket unavailable: {xsock}')
    external = pathlib.Path(assets())
    selected = pathlib.Path(os.environ.get('ATOK_DICUT_BUILD_DIR',
                           pathlib.Path(os.environ.get('ATOK_DICUT_STAGE', ROOT / 'build/dicut-xim-check-ready-20261015-01')) / 'propertyaux')).expanduser().absolute()
    if selected.is_symlink() or not selected.is_dir() or selected.resolve(strict=True) != selected:
        raise RuntimeError('Selected DicUT bridge stage must be a real directory')
    stage = selected.parent
    manifest = stage / 'SHA256SUMS'
    if not manifest.is_file():
        raise RuntimeError(f'Missing immutable DicUT stage manifest: {manifest}')
    expected_files = {'fcitx5/atokx3.so', 'worker/atok-worker',
                      'propertyaux/propertyaux-launcher', 'propertyaux/libiiimcf.so.3',
                      'propertyaux/libiiimp.so.1'}
    entries = set()
    for line in manifest.read_text().splitlines():
        expected, relative = line.split(maxsplit=1)
        relative = relative.lstrip('*')
        artifact = stage / relative
        entries.add(relative)
        digest = hashlib.sha256(artifact.read_bytes()).hexdigest() if artifact.is_file() else ''
        if digest != expected:
            raise RuntimeError(f'DicUT stage manifest mismatch: {artifact}')
    if entries != expected_files:
        raise RuntimeError('DicUT stage manifest does not attest exactly the five required artifacts')
    required = [external / 'root/opt/atokx3/lib/client/xaux/DicUTAux',
                external / 'root/etc/opt/atokx3', selected / 'propertyaux-launcher',
                selected / 'libiiimcf.so.3', selected / 'libiiimp.so.1']
    if not all(path.exists() for path in required):
        raise RuntimeError('Missing DicUT product/stage prerequisites: ' + ', '.join(str(p) for p in required if not p.exists()))
    if args.from_menu:
        outputs = menu_output(session)
    else:
        output = session / 'dicut-output'
        output.mkdir(mode=0o700)
        outputs = contextlib.nullcontext(output)
    with outputs as output:
        container_name = 'atok-dicut-' + uuid.uuid4().hex
        os.environ['ATOK_DICUT_ALLOW_INITIAL_VIEW'] = '1'
        os.environ['ATOK_AUX_TOOL'] = 'DicUTAux'
        for permission in ('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE', 'ATOK_PROPERTYAUX_ALLOW_KANA_SAVE',
                           'ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY'):
            os.environ.pop(permission, None)
        trace_startup = args.trace_startup or (args.from_menu and os.environ.get('ATOK_DICUT_TRACE_STARTUP') == '1')
        cmd = command(session, container_name, args.display, authority, trace_startup=trace_startup)
        if args.dry_run:
            print(subprocess.list2cmdline(cmd))
            return
        log_path = output / 'dicut.log'
        if log_path.exists():
            raise RuntimeError('DicUT output already exists; prepare a new fresh trial')
        with log_path.open('x') as log:
            print(f'Initial display is verified; editing is unverified. Real home/existing dictionaries are not connected; writes may affect the disposable store. Logs: {log_path}\nCtrl+C stops this container.', flush=True)
            try:
                process = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, start_new_session=args.from_menu)
                if args.from_menu:
                    wait_gui(process, container_name, args.owner_pid, owner_identity)
                else:
                    if process.wait() != 0:
                        raise subprocess.CalledProcessError(process.returncode, cmd)
            except KeyboardInterrupt:
                subprocess.run(['docker', 'stop', '--time=2', container_name], check=False, timeout=15)


if __name__ == '__main__':
    main()
