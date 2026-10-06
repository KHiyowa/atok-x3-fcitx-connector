#!/usr/bin/env python3
"""Launch the isolated Qt6 window from Fcitx; never connect to worker.sock."""
import argparse
import fcntl
import os
import pathlib
import stat
import subprocess
import sys


def acquire_lock(socket_path):
    path = pathlib.Path(socket_path)
    parent, target = path.parent.lstat(), path.lstat()
    if (not path.is_absolute() or not stat.S_ISDIR(parent.st_mode) or
            not stat.S_ISSOCK(target.st_mode) or parent.st_uid != os.getuid() or
            target.st_uid != os.getuid() or parent.st_mode & 0o077 or
            target.st_mode & 0o077):
        raise ValueError('private same-UID management socket required')
    fd = os.open(str(path) + '.qt.lock', os.O_CREAT | os.O_RDWR | os.O_NOFOLLOW |
                 os.O_CLOEXEC, 0o600)
    try:
        info = os.fstat(fd)
        if (not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid() or
                info.st_mode & 0o077 or info.st_nlink != 1):
            raise ValueError('unsafe settings window lock')
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except Exception:
        os.close(fd)
        raise
    return fd


def launch(schema, manager_socket):
    # Hold the lock throughout the child lifetime; do not unlink it (inode race).
    fd = acquire_lock(manager_socket)
    try:
        env = os.environ.copy()
        # The prototype owns one input context. Do not let this window create
        # another through the Qt Fcitx input module or XIM.
        env['QT_IM_MODULE'] = 'compose'
        env['XMODIFIERS'] = '@im=none'
        script = pathlib.Path(__file__).with_name('qt_settings.py')
        return subprocess.run([sys.executable, str(script), str(schema),
                               '--manager-socket', str(manager_socket)], env=env).returncode
    finally:
        os.close(fd)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('schema', type=pathlib.Path)
    parser.add_argument('--manager-socket', required=True, type=pathlib.Path)
    args = parser.parse_args()
    try:
        return launch(args.schema, args.manager_socket)
    except BlockingIOError:
        print('ATOK settings window is already open; use the existing window.', file=sys.stderr)
        return 0
    except (OSError, ValueError) as error:
        print('ATOK settings launch rejected: ' + str(error), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
