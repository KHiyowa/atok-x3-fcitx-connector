#!/usr/bin/env python3
"""Plan and launch an isolated native GTK2 PropertyAux GUI trial."""
import argparse
import contextlib
import fcntl
import os
import pathlib
import re
import signal
import socket
import subprocess
import sys
import uuid
import stat

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))
from external_paths import assets


def process_identity(pid):
    try:
        status = pathlib.Path(f'/proc/{pid}/status').read_text()
        uid = int(re.search(r'^Uid:\s+(\d+)', status, re.M).group(1))
        raw = pathlib.Path(f'/proc/{pid}/stat').read_text()
        fields = raw[raw.rfind(')') + 2:].split()
        return uid, fields[19]
    except (OSError, ValueError, AttributeError, IndexError):
        return None


def owner_alive(pid, identity):
    current = process_identity(pid)
    return identity is not None and current is not None and current == identity


@contextlib.contextmanager
def menu_output(session):
    session = pathlib.Path(session)
    parent = session / 'propertyaux-menu'
    try:
        parent.mkdir(mode=0o700)
    except FileExistsError:
        pass
    pst = parent.lstat()
    if stat.S_ISLNK(pst.st_mode) or not stat.S_ISDIR(pst.st_mode) or pst.st_uid != os.getuid() or pst.st_mode & 0o077:
        raise RuntimeError('Unsafe PropertyAux menu output directory')
    lock_path = parent / 'launch.lock'
    try:
        fd = os.open(lock_path, os.O_CREAT | os.O_RDWR | getattr(os, 'O_NOFOLLOW', 0), 0o600)
    except OSError as exc:
        raise RuntimeError('Unsafe PropertyAux menu launch lock') from exc
    try:
        st = os.fstat(fd)
        if not stat.S_ISREG(st.st_mode) or st.st_uid != os.getuid() or st.st_mode & 0o077:
            raise RuntimeError('Unsafe PropertyAux menu launch lock')
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as exc:
            raise RuntimeError('PropertyAux menu launch already active') from exc
        launch = parent / ('launch-' + uuid.uuid4().hex)
        launch.mkdir(mode=0o700)
        yield launch
    finally:
        os.close(fd)


def wait_gui(proc, name, owner_pid=None, owner_identity=None):
    try:
        if owner_pid is None:
            proc.wait()
            return
        while True:
            try:
                proc.wait(timeout=0.5)
                return
            except subprocess.TimeoutExpired:
                if not owner_alive(owner_pid, owner_identity):
                    subprocess.run(['docker', 'stop', '--time=2', name], check=False, timeout=15)
                    proc.wait()
                    return
    except KeyboardInterrupt:
        subprocess.run(['docker', 'stop', '--time=2', name], check=False, timeout=15)
        proc.wait()


def command(session, name, display, xauthority, trace_startup=False):
    """Return a deterministic Docker argv; filesystem checks belong to main()."""
    external = pathlib.Path(assets())
    session = pathlib.Path(session)
    authority = pathlib.Path(xauthority)
    if not re.fullmatch(r':[0-9]+(?:\.[0-9]+)?', display):
        raise ValueError('DISPLAY must be a local X display such as :0 or :1.0')
    number = display[1:].split('.', 1)[0]
    x_socket = pathlib.Path('/tmp/.X11-unix') / ('X' + number)
    bridge = pathlib.Path(os.environ.get('ATOK_PROPERTYAUX_BUILD_DIR', ROOT / 'build/propertyaux')).expanduser().absolute()
    if bridge.is_symlink() or ROOT in bridge.parents and bridge == ROOT / 'build':
        raise ValueError('Unsafe PropertyAux build directory')
    product_executable = '/opt/atokx3/lib/client/xaux/PropertyAux'
    default_image = ('atok-propertyaux-runtime:trixie-diagnostic' if trace_startup
                     else 'atok-propertyaux-runtime:trixie')
    image = os.environ.get('ATOK_PROPERTYAUX_RUNTIME_IMAGE', default_image)
    # The launcher consumes the genuine product executable through its existing
    # installation path; the bridge itself is supplied by this build only.
    argv = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', name,
            '--network=none', '--read-only', '--cap-drop=ALL',
            '--security-opt=no-new-privileges', '--pids-limit=32', '--memory=512m',
            '--user=1000:1000', '--ulimit=core=0', '--env=HOME=/tmp/home',
            '--env', 'XDG_CONFIG_HOME=/tmp/home/.config',
            '--env', 'XDG_CACHE_HOME=/tmp/home/.cache',
            '--env', 'XDG_DATA_HOME=/tmp/home/.local/share',
            '--env', 'XDG_RUNTIME_DIR=/tmp/runtime',
            '--env', 'GTK_IM_MODULE=gtk-im-context-simple',
            '--env', 'XMODIFIERS=@im=none',
            '--env=LANG=C.UTF-8', '--hostname', socket.gethostname(),
            '--env', f'DISPLAY={display}',
            '--env', 'XAUTHORITY=/run/propertyaux/Xauthority',
            '--env', 'ATOK_AUX_SOCKET=/ipc/aux.sock',
            '--env', 'DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/propertyaux-no-session-bus',
            '--env', 'LD_LIBRARY_PATH=/bridge:/opt/atokx3/lib/client:/legacy/usr/lib/i386-linux-gnu:/legacy/usr/lib:/product/usr/lib',
            '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000',
            '--tmpfs=/tmp/home:rw,nosuid,nodev,size=8m,uid=1000,gid=1000',
            '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700']
    for source, target in ((external / 'root/opt/atokx3', '/opt/atokx3'),
                           (external / 'root/etc/opt/atokx3', '/etc/opt/atokx3'),
                           (external / 'root', '/product'),
              (bridge, '/bridge'),
                           (session / 'ipc', '/ipc'),
                           (authority, '/run/propertyaux/Xauthority'),
                           (x_socket, str(x_socket))):
        argv += ['--mount', f'type=bind,source={source},target={target},readonly']
    if trace_startup or os.environ.get('ATOK_IPC_DIAG') == '1':
        argv += ['--env', 'ATOK_IPC_DIAG=1']
    if os.environ.get('ATOK_PROPERTYAUX_ALLOW_KANA_SAVE') == '1':
        argv += ['--env', 'ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1']
    if os.environ.get('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE') == '1':
        argv += ['--env', 'ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1']
    if os.environ.get('ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY') == '1':
        argv += ['--env', 'ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1']
    bootstrap = ('set -eu; umask 077; '
             'mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$XDG_DATA_HOME" "$XDG_RUNTIME_DIR"; '
             'chmod 700 "$XDG_RUNTIME_DIR"; '
             'printf "PAUX_RUNTIME phase=prepared HOME=%s XDG_CONFIG_HOME=%s XDG_CACHE_HOME=%s XDG_DATA_HOME=%s XDG_RUNTIME_DIR=%s GTK_IM_MODULE=%s XMODIFIERS=%s DISPLAY=%s\\n" '
             '"$HOME" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME" "$XDG_DATA_HOME" "$XDG_RUNTIME_DIR" "$GTK_IM_MODULE" "$XMODIFIERS" "$DISPLAY" >&2; '
             'printf "PAUX_RUNTIME phase=exec executable=%s DISPLAY=%s\\n" '
             f'"{product_executable}" "$DISPLAY" >&2; '
             f'export LD_PRELOAD=/bridge/libiiimcf.so.3; exec -a jp.co.justsystem.atokx3.PropertyAux {product_executable}')
    if trace_startup:
        syscalls = ('socket,socketpair,connect,poll,ppoll,select,pselect6,open,openat,close,'
                    'fcntl,access,stat,lstat,fstat,newfstatat,read,write,readv,writev,'
                    'recvfrom,sendto,recvmsg,sendmsg')
        raw = 'read,write,readv,writev,recvfrom,sendto,recvmsg,sendmsg'
        traced = ('test -x "$0" || { echo "Startup trace requested but /usr/bin/strace '
                  'is missing; use the diagnostic image" >&2; exit 127; }; exec "$0" "$@"')
        argv += ['--entrypoint=/bridge/propertyaux-launcher', image,
                 '/bin/bash', '-c', traced, '/usr/bin/strace', '-f', '-tt',
                 '-e', 'trace=' + syscalls, '-e', 'raw=' + raw,
                 '/bin/bash', '-c', bootstrap]
    else:
        argv += ['--entrypoint=/bridge/propertyaux-launcher', image,
                 '/bin/bash', '-c', bootstrap]
    return argv


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('session', type=pathlib.Path)
    p.add_argument('display')
    p.add_argument('xauthority', type=pathlib.Path)
    p.add_argument('--dry-run', action='store_true')
    p.add_argument('--trace-startup', action='store_true',
                   help='opt in to metadata-only syscall tracing; requires diagnostic image')
    p.add_argument('--allow-kana-save', action='store_true', help='enable experimental single kana-mode save policy')
    p.add_argument('--from-menu', action='store_true')
    p.add_argument('--owner-pid', type=int)
    a = p.parse_args()
    if a.allow_kana_save:
        os.environ['ATOK_PROPERTYAUX_ALLOW_KANA_SAVE'] = '1'
    if os.getuid() != 1000:
        raise RuntimeError('PropertyAux trial requires host UID 1000; do not remap the worker UID')
    session = a.session.resolve(strict=True)
    owner_identity = None
    if a.from_menu:
        if not a.owner_pid:
            raise RuntimeError('Menu launch requires --owner-pid')
        owner_identity = process_identity(a.owner_pid)
        if not owner_identity or owner_identity[0] != 1000:
            raise RuntimeError('Menu owner must be a live UID 1000 process')
    elif a.owner_pid is not None:
        raise RuntimeError('--owner-pid requires --from-menu')
    ipc = session / 'ipc'
    if session.parent != pathlib.Path('/tmp/opencode') or not session.name.startswith('atok-gui-'):
        raise RuntimeError('Expected a private prepared GUI trial directory')
    st = session.stat()
    ist = ipc.lstat()
    if st.st_uid != 1000 or st.st_mode & 0o077 or ipc.is_symlink() or not ipc.is_dir() or ist.st_uid != 1000 or ist.st_mode & 0o077:
        raise RuntimeError('Expected UID 1000 private session and IPC directory')
    try:
        socket_info = (ipc / 'aux.sock').lstat()
    except FileNotFoundError as exc:
        raise RuntimeError('Missing or unsafe ipc/aux.sock: start the isolated Fcitx5 trial with its PropertyAux AuxService first; no reconnect/replay is performed') from exc
    if not (ipc / 'aux.sock').is_socket() or socket_info.st_uid != 1000 or socket_info.st_mode & 0o777 != 0o600:
        raise RuntimeError('Missing or unsafe ipc/aux.sock: start the isolated Fcitx5 trial with its PropertyAux AuxService first; no reconnect/replay is performed')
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
    bridge = pathlib.Path(os.environ.get('ATOK_PROPERTYAUX_BUILD_DIR', ROOT / 'build/propertyaux')).expanduser().absolute()
    paths = [product / 'root/opt/atokx3', product / 'root/etc/opt/atokx3',
             product / 'root/usr/lib/iiim/le/atokx3',
             product / 'root/opt/atokx3/lib/client/xaux/PropertyAux',
             bridge / 'propertyaux-launcher', bridge / 'libiiimcf.so.3', bridge / 'libiiimp.so.1']
    missing = [str(path) for path in paths if not path.exists()]
    if missing:
        raise RuntimeError('Missing product/runtime prerequisites; prepare the isolated trial first: ' + ', '.join(missing))
    if not a.from_menu and ((session / 'propertyaux-started').exists() or (session / 'propertyaux.log').exists()):
        raise RuntimeError('PropertyAux trial output already exists; preserve it and prepare a new session')
    name = 'atok-propertyaux-' + uuid.uuid4().hex
    cmd = command(session, name, a.display, auth, trace_startup=a.trace_startup)
    if a.trace_startup:
        print('PAUX_TRACE plan=metadata-only io-payloads=raw', file=sys.stderr)
    if a.dry_run:
        print(subprocess.list2cmdline(cmd))
        return
    if a.from_menu:
        with menu_output(session) as output:
            with (output / 'propertyaux.log').open('x') as log:
                def stop_menu_gui(_signum, _frame):
                    raise KeyboardInterrupt
                signal.signal(signal.SIGTERM, stop_menu_gui)
                proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
                with contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
                    wait_gui(proc, name, a.owner_pid, owner_identity)
    else:
        with (session / 'propertyaux-started').open('x') as marker:
            marker.write('Single use GUI trial\n')
        with (session / 'propertyaux.log').open('x') as log:
            def stop_gui(_signum, _frame):
                raise KeyboardInterrupt
            signal.signal(signal.SIGTERM, stop_gui)
            proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT)
            print('PropertyAux: only input method changes can be saved; all other changes are discarded. Ctrl+C closes only this GUI container.', flush=True)
            with contextlib.redirect_stdout(log), contextlib.redirect_stderr(log):
                wait_gui(proc, name)


if __name__ == '__main__':
    main()
