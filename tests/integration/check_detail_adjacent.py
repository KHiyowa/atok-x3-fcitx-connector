#!/usr/bin/env python3
"""Wire-level trial in a private headless compositor AND a private session bus.

Run through dbus-run-session in Docker; never mount the host display/session bus.
This is not proof of actual KWin focus behavior or multi-monitor correctness.
"""
import argparse
import json
import os
from pathlib import Path
import re
import select
import struct
import subprocess
import time


def wait_for(check, label, timeout=8):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if check():
            return
        time.sleep(0.025)
    raise AssertionError('timeout: ' + label)


def frame(action, generation):
    identity = dict(session=1, contextGeneration=1, compositionGeneration=generation,
                    ordinal=1 if action == 'display' else 0, dictionaryId='homonym')
    obj = dict(version=1, action=action, identity=identity)
    if action == 'display':
        obj.update(token='ADJACENT-SECRET-TOKEN', format='plain', kind='homonym',
                   heading='ADJACENT-SECRET-HEADING', dictionaries=[dict(
                       id='homonym', name='example', body='ADJACENT-SECRET-BODY')])
    payload = json.dumps(obj).encode()
    return struct.pack('>I', len(payload)) + payload


def line(proc):
    if not select.select([proc.stdout], [], [], 5)[0]:
        raise AssertionError('private test driver response timeout')
    return proc.stdout.readline().strip()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--viewer', required=True)
    parser.add_argument('--driver', required=True)
    parser.add_argument('--out', required=True)
    args = parser.parse_args()
    if os.environ.get('ATOK_DETAIL_TEST_PRIVATE_BUS') != '1':
        raise SystemExit('Run with dbus-run-session and ATOK_DETAIL_TEST_PRIVATE_BUS=1 in Docker')
    out = Path(args.out)
    out.mkdir(mode=0o700)  # A fresh evidence directory is mandatory.
    runtime = out / 'runtime'
    runtime.mkdir(mode=0o700)
    config = out / 'sway.conf'
    config.write_text('output * bg #000000 solid_color\noutput * mode 1280x720\n')
    env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), XDG_SESSION_TYPE='wayland',
               XDG_CURRENT_DESKTOP='sway', WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1',
               WLR_RENDERER='pixman', WLR_LIBINPUT_NO_DEVICES='1', WLR_NO_HARDWARE_CURSORS='1',
               LIBGL_ALWAYS_SOFTWARE='1')
    children = []
    handles = []
    def peer(mode):
        proc = subprocess.Popen([args.driver, mode], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, env=env)
        children.append(proc)
        assert line(proc) == (b'OWNER' if mode == '--owner' else b'UNTRUSTED')
        return proc
    def send(proc, obj, allow_error=False):
        proc.stdin.write(json.dumps(obj).encode() + b'\n')
        proc.stdin.flush()
        reply=line(proc)
        assert reply in ((b'SENT',b'ERROR') if allow_error else (b'SENT',)), 'placement endpoint missing or method failed'
    def active(x, y, width=80, height=200):
        return dict(version=1, active=True, windowId=2, x=x, y=y, width=width, height=height)
    try:
        # Must fail before touching any display if the claimed test owner is unavailable.
        owner = peer('--owner')
        untrusted = peer('--untrusted')
        sway_log = open(out / 'sway.log', 'wb'); handles.append(sway_log)
        sway = subprocess.Popen(['sway', '--config', str(config), '--debug'], env=env,
                                stdout=sway_log, stderr=subprocess.STDOUT)
        children.append(sway)
        def sockets():
            return [p for p in runtime.glob('wayland-*') if p.is_socket()]
        wait_for(lambda: sway.poll() is not None or sockets(), 'private compositor socket')
        assert sway.poll() is None
        wayland = sockets()[0].name
        stderr_path = out / 'viewer.stderr'
        viewer_log = open(stderr_path, 'wb'); handles.append(viewer_log)
        viewer_env = dict(env, WAYLAND_DISPLAY=wayland, QT_QPA_PLATFORM='wayland',
                          QT_LOGGING_RULES='*.debug=false', WAYLAND_DEBUG='1', ATOK_FCITX_TRACE_DETAIL='1')
        viewer = subprocess.Popen([args.viewer], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                                  stderr=viewer_log, env=viewer_env)
        children.append(viewer)
        def log():
            return stderr_path.read_bytes()
        def committed_margin(marker, offset=0):
            data=log()
            surface=re.search(rb'get_layer_surface\(new id [^,]+, (wl_surface[#@]\d+),',data)
            index=data.find(marker,offset)
            return surface is not None and index>=0 and surface[1]+b'.commit()' in data[index:]
        viewer.stdin.write(frame('display',1)); viewer.stdin.flush()
        wait_for(lambda: b'event=display' in log(), 'initial display')
        assert b'set_anchor(9)' in log() and b'set_margin(12, 12, 0, 0)' in log()
        send(owner, active(100,200))
        wait_for(lambda: committed_margin(b'set_margin(200, 0, 0, 188)'), 'right-side margin update and commit')
        assert b'set_anchor(5)' in log()
        # Another caller with the same UID must not clear the authenticated lease.
        offset=len(log())
        send(untrusted,dict(version=1,active=False),allow_error=True)
        send(untrusted,dict(version=1,active=False,body='ADJACENT-SECRET-PACKET'),allow_error=True)
        time.sleep(0.35)
        assert b'set_anchor(9)' not in log()[offset:], 'untrusted caller cleared trusted geometry'
        offset=len(log())
        malformed=active(100,200)
        malformed['body']='ADJACENT-SECRET-TRUSTED'
        send(owner,malformed,allow_error=True)
        wait_for(lambda: b'set_anchor(9)' in log()[offset:] and
                 committed_margin(b'set_margin(12, 12, 0, 0)',offset),
                 'invalid trusted metadata clears placement, not content')
        send(owner,active(1000,500))
        wait_for(lambda: committed_margin(b'set_margin(300, 0, 0, 432)'), 'left-side and bottom clamp plus commit')
        offset=len(log())
        time.sleep(1.0)
        send(untrusted,active(1000,500),allow_error=True)
        wait_for(lambda: b'set_anchor(9)' in log()[offset:] and
                 committed_margin(b'set_margin(12, 12, 0, 0)',offset),
                 'lease expiry restores fixed placement; untrusted caller cannot refresh it', 1.25)
        # Geometry must not show a hidden viewer or bypass composition tombstones.
        viewer.stdin.write(frame('hide',2)); viewer.stdin.flush()
        wait_for(lambda: b'event=hide' in log(), 'content-driven hide')
        send(owner,active(100,200))
        time.sleep(0.2)
        viewer.stdin.close(); viewer.stdin=None
        assert viewer.wait(timeout=5)==0
        data=log()
        assert data.count(b'get_layer_surface(')==1, 'placement remapped the surface'
        assert data.count(b'event=show ')==1, 'geometry resurrected or remapped the viewer'
        assert b'set_keyboard_interactivity(0)' in data
        for forbidden in (b'set_keyboard_interactivity(1)', b'set_keyboard_interactivity(2)',
                          b'xdg_toplevel', b'ADJACENT-SECRET'):
            assert forbidden not in data, forbidden
        print('PASS private single-output wire trial: right/left/clamp/expiry/auth/no-remap/no-resurrection')
    finally:
        for child in reversed(children):
            if child.poll() is None:
                child.terminate()
                try:
                    child.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    child.kill(); child.wait()
        for handle in handles:
            handle.close()


if __name__ == '__main__':
    main()
