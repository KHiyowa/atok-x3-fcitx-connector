#!/usr/bin/env python3
"""Run real DicUT under isolated Xvfb/Fcitx and observe the fresh worker IPC.

No host display/bus is shared.  The optional input probe uses only XTest ASCII
key events and is attempted only when the passive GTK observer sees an empty,
focused GtkEntry.
"""
import argparse
from contextlib import ExitStack
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import uuid

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))
sys.path.insert(0, str(ROOT / 'tests/ipc'))
from dicut_test_proxy import WorkerProxy
import check_worker


def atomic_json(path, data):
    temporary = path.with_name(path.name + f'.tmp.{os.getpid()}')
    temporary.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    os.replace(temporary, path)


def stage_info():
    configured = os.environ.get('ATOK_DICUT_STAGE')
    if not configured:
        raise RuntimeError('Select an attested current stage explicitly with ATOK_DICUT_STAGE')
    candidate = Path(configured).expanduser().absolute()
    if candidate.is_symlink() or not candidate.is_dir():
        raise RuntimeError('ATOK_DICUT_STAGE must name a real stage directory')
    stage = candidate.resolve(strict=True)
    expected = {'fcitx5/atokx3.so', 'worker/atok-worker',
                'propertyaux/propertyaux-launcher', 'propertyaux/libiiimcf.so.3',
                'propertyaux/libiiimp.so.1'}
    entries = set()
    for line in (stage / 'SHA256SUMS').read_text(encoding='utf-8').splitlines():
        digest, relative = line.split(maxsplit=1)
        relative = relative.lstrip('*')
        artifact = stage / relative
        if not artifact.is_file() or hashlib.sha256(artifact.read_bytes()).hexdigest() != digest:
            raise RuntimeError(f'Attested stage file mismatch: {artifact}')
        entries.add(relative)
    if entries != expected:
        raise RuntimeError('Selected stage manifest does not attest exactly the five required artifacts')
    return stage


def run_capture(command, timeout=20):
    return subprocess.run(command, check=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, text=True, timeout=timeout).stdout


def wait_for(predicate, timeout, description, log_path=None, process=None):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        if process is not None and process.poll() is not None:
            detail = f'; see {log_path}' if log_path else ''
            raise RuntimeError(f'container exited {process.returncode} while waiting for {description}{detail}')
        time.sleep(.05)
    detail = f'; see {log_path}' if log_path else ''
    raise TimeoutError(f'timed out waiting for {description}{detail}')


def gui_script():
    return r'''#!/bin/sh
set -eu
app=
prime=
wm=
cleanup() {
  if test -n "$app"; then kill "$app" 2>/dev/null || true; wait "$app" 2>/dev/null || true; fi
  if test -n "$prime"; then kill "$prime" 2>/dev/null || true; wait "$prime" 2>/dev/null || true; fi
  if test -n "$wm"; then kill "$wm" 2>/dev/null || true; wait "$wm" 2>/dev/null || true; fi
  if test -f /tmp/product.log; then cp /tmp/product.log /evidence/product.log; fi
}
trap cleanup EXIT INT TERM
mkdir -p /tmp/home/.config /tmp/home/.cache /tmp/home/.local/share /tmp/runtime
chmod 700 /tmp/runtime
export HOME=/tmp/home XDG_CONFIG_HOME=/tmp/home/.config XDG_CACHE_HOME=/tmp/home/.cache
export XDG_DATA_HOME=/tmp/home/.local/share XDG_RUNTIME_DIR=/tmp/runtime
export GTK_IM_MODULE=xim XMODIFIERS=@im=fcitx DISPLAY=:99 XAUTHORITY=/run/dicut/Xauthority
export ATOK_AUX_SOCKET=/ipc/aux.sock DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dicut-no-session-bus
export LD_LIBRARY_PATH=/bridge:/opt/atokx3/lib/client:/legacy/usr/lib/i386-linux-gnu:/legacy/usr/lib:/product/usr/lib
export ATOK_XIM_READBACK_JSON=/evidence/readback.json
env -u LD_PRELOAD xdpyinfo >/dev/null 2>&1
printf 'DICUT_XIM phase=exec display=%s gtk_im=%s xmodifiers=%s\n' "$DISPLAY" "$GTK_IM_MODULE" "$XMODIFIERS" >&2
# Manage windows from startup so normal close requests are routed through
# WM_DELETE_WINDOW. Input clicks below are adjusted to the managed client origin.
env -u LD_PRELOAD openbox --sm-disable >/tmp/openbox.log 2>&1 &
wm=$!
wm_ready=0
for i in $(seq 1 100); do
  if env -u LD_PRELOAD xprop -root _NET_SUPPORTING_WM_CHECK 2>/dev/null | grep -q 'window id'; then wm_ready=1; break; fi
  kill -0 "$wm" 2>/dev/null || { cat /tmp/openbox.log >&2; exit 20; }
  sleep .05
done
test "$wm_ready" = 1 || { cat /tmp/openbox.log >&2; exit 20; }
# Prime Engine's normal worker session through a separate real GTK2/XIM client.
/usr/local/bin/atok-xim-prime >/tmp/xim-prime.log 2>&1 &
prime=$!
prime_window=
for i in $(seq 1 100); do
  prime_window=$(env -u LD_PRELOAD xdotool search --name '^ATOK XIM prime$' 2>/dev/null | head -n 1 || true)
  test -n "$prime_window" && break
  sleep .05
done
test -n "$prime_window" || { cat /tmp/xim-prime.log >&2; exit 22; }
env -u LD_PRELOAD xdotool windowfocus --sync "$prime_window"
sleep 1
printf 'DICUT_XIM phase=xim_prime window=%s\n' "$prime_window" >&2
touch /evidence/private/prime.focus.ready.tmp
mv /evidence/private/prime.focus.ready.tmp /evidence/private/prime.focus.ready
for i in $(seq 1 300); do
  test -f /evidence/private/engine.ready && break
  test ! -f /evidence/private/activation.failed || { cat /evidence/private/activation.failed >&2; exit 21; }
  sleep .1
done
test -f /evidence/private/engine.ready || { echo 'timed out waiting for verified active Fcitx XIM session' >&2; exit 21; }
printf 'DICUT_XIM phase=engine_session_ready\n' >&2
LD_PRELOAD=/usr/local/lib/libdicut-xim-observer.so:/bridge/libiiimcf.so.3 \
  /opt/atokx3/lib/client/xaux/DicUTAux >/tmp/product.log 2>&1 &
app=$!
found=
for i in $(seq 1 300); do
  kill -0 "$app" 2>/dev/null || { cat /tmp/product.log >&2; exit 23; }
  if test "$((i % 40))" = 0; then
    { printf 'poll=%s pid=%s exe=' "$i" "$app"; readlink "/proc/$app/exe" 2>/dev/null || true; env -u LD_PRELOAD xwininfo -root -tree 2>&1; } >>/evidence/window-poll.log
  fi
  for wid in $(env -u LD_PRELOAD xwininfo -root -tree 2>/dev/null | awk '/ATOK 辞書ユーティリティ/ && $1 ~ /^0x/ {print $1}'); do
    env -u LD_PRELOAD xdotool windowfocus --sync "$wid" >/dev/null 2>&1 || true
    info=$(env -u LD_PRELOAD xwininfo -id "$wid" 2>/dev/null || true)
    map=$(printf '%s\n' "$info" | awk -F: '/Map State:/ {sub(/^ /,"",$2); print $2; exit}')
    width=$(printf '%s\n' "$info" | awk -F: '/Width:/ {gsub(/ /,"",$2); print $2; exit}')
    height=$(printf '%s\n' "$info" | awk -F: '/Height:/ {gsub(/ /,"",$2); print $2; exit}')
    x=$(printf '%s\n' "$info" | awk -F: '/Absolute upper-left X:/ {gsub(/ /,"",$2); print $2; exit}')
    y=$(printf '%s\n' "$info" | awk -F: '/Absolute upper-left Y:/ {gsub(/ /,"",$2); print $2; exit}')
    if test "$map" = IsViewable && test -n "$width" && test -n "$height" && test -n "$x" && test -n "$y"; then
      printf '{"window_id":"%s","window_map_state":"%s","window_x":%s,"window_y":%s,"window_width":%s,"window_height":%s}\n' "$wid" "$map" "$x" "$y" "$width" "$height" >/evidence/window.json.tmp
      mv /evidence/window.json.tmp /evidence/window.json
      found=1; break
    fi
  done
  test "${found:-}" = 1 && break
  sleep .1
done
if test "${found:-}" != 1; then env -u LD_PRELOAD xwininfo -root -tree >/evidence/window-tree.txt 2>&1 || true; cat /tmp/product.log >&2; exit 24; fi
printf 'DICUT_XIM phase=window_viewable pid=%s\n' "$app" >&2
wid=$(env -u LD_PRELOAD xdotool search --onlyvisible --name 'ATOK 辞書ユーティリティ' 2>/dev/null | head -n 1 || true)
if test -n "$wid"; then env -u LD_PRELOAD xdotool windowfocus --sync "$wid"; fi
touch /evidence/private/dicut.focus.ready.tmp
mv /evidence/private/dicut.focus.ready.tmp /evidence/private/dicut.focus.ready
while test ! -f /evidence/private/gui-close.request; do
  kill -0 "$app" 2>/dev/null || break
  sleep .1
done
if test -f /evidence/private/gui-close.request; then
  touch /evidence/private/close-wm.ready.tmp
  mv /evidence/private/close-wm.ready.tmp /evidence/private/close-wm.ready
fi
if wait "$app"; then app_status=0; else app_status=$?; fi
app=
if test -f /evidence/private/gui-close.request && test "$app_status" -ne 143; then
  close_method=$(cat /evidence/private/gui-close.request)
  case "$close_method" in Escape_key_event|WM_DELETE_WINDOW_event) ;; *) close_method=invalid_close_request ;; esac
  printf '{"method":"%s","product_exit_status":%s}\n' "$close_method" "$app_status" >/evidence/gui-close.json.tmp
elif test -f /evidence/private/gui-close.request; then
  close_method=$(cat /evidence/private/gui-close.request)
  case "$close_method" in Escape_key_event|WM_DELETE_WINDOW_event) close_method="${close_method}_did_not_close" ;; *) close_method=invalid_close_request ;; esac
  printf '{"method":"%s","product_exit_status":%s}\n' "$close_method" "$app_status" >/evidence/gui-close.json.tmp
else
  printf '{"method":"unrequested_exit","product_exit_status":%s}\n' "$app_status" >/evidence/gui-close.json.tmp
fi
mv /evidence/gui-close.json.tmp /evidence/gui-close.json
'''


def summary_template(output, stage, addon_hash):
    return {
        'phase': 'bootstrap', 'real_gui': False, 'real_le': False,
        'real_fcitx_engine': False, 'fresh_tmpfs': False,
        'network_none': True, 'product_readonly': False,
        'gui_aux_role_alive': False, 'host_display_used': False,
        'input_backend': 'XIM', 'input_injection': 'not_run',
        'entry_readback_source': 'GTK2_widget_readback', 'entry_text_before_input': None,
        'typed_preedit': None, 'worker_key_request_count': 0,
        'commit_source': None, 'commits': [], 'entry_text_after_commit': None,
        'worker_key_events': [], 'proxy_snapshot_count': 0, 'proxy_decode_errors': [],
        'window_map_state': None, 'fcitx_alive_after_gui_close': False,
        'normal_engine_session_ready': False, 'gui_close_method': None,
        'gui_process_exited': False,
        'fcitx_normal_shutdown': False, 'worker_eof_status': None,
        'stage': str(stage), 'fcitx_addon_sha256': addon_hash,
        'evidence_dir': str(output),
        'blocked_reason': 'Integration has not yet reached the real GUI bootstrap.',
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--try-input', action='store_true',
                        help='send ASCII a/Space/Return only if GTK reports a focused empty entry')
    parser.add_argument('--startup-seconds', type=float, default=4.0)
    args = parser.parse_args()
    output = args.output_dir.expanduser().resolve()
    if output == ROOT or ROOT in output.parents:
        raise SystemExit('evidence must be outside the repository')
    if output.exists() and any(output.iterdir()):
        raise SystemExit(f'evidence directory must be new and empty: {output}')
    output.mkdir(parents=True, exist_ok=True, mode=0o700)
    os.chmod(output, 0o700)
    if os.getuid() != 1000:
        raise SystemExit('isolated probe requires host UID 1000; do not weaken socket peer checks')
    # Existing check_worker already enforces network=none, rootfs ro, peer UID,
    # product ro and tmpfs store. If the host lacks legacy 32-bit dirs, use the
    # matching Tríxie runtime image's own libraries instead of host bind mounts.
    if not Path('/lib32').is_dir() or not Path('/usr/lib32').is_dir():
        os.environ.setdefault('ATOK_TEST_CONTAINER_LIBS', '1')
        os.environ.setdefault('ATOK_TEST_IMAGE', os.environ.get(
            'ATOK_DICUT_GUI_IMAGE', 'atok-dicut-ui-xim:trixie'))
    os.environ.setdefault('ATOK_IPC_DIAG', '1')
    stage = stage_info()
    addon = stage / 'fcitx5/atokx3.so'
    addon_hash = hashlib.sha256(addon.read_bytes()).hexdigest()
    summary = summary_template(output, stage, addon_hash)
    atomic_json(output / 'summary.json', summary)

    private = output / 'private'
    private.mkdir(mode=0o700)
    xdir = private / 'X11-unix'
    xdir.mkdir(mode=0o700)
    config = private / 'config'
    data = private / 'data'
    addon_dir = private / 'addon'
    runtime = private / 'runtime'
    for directory in (config, data, addon_dir, runtime):
        directory.mkdir(mode=0o700)
    (config / 'profile').write_text(
        '[Groups/0]\nName=ATOK isolated test\nDefault Layout=us\nDefaultIM=atokx3\n\n'
        '[Groups/0/Items/0]\nName=keyboard-us\nLayout=\n\n'
        '[Groups/0/Items/1]\nName=atokx3\nLayout=\n\n'
        '[GroupOrder]\n0=ATOK isolated test\n', encoding='utf-8')
    (data / 'addon').mkdir()
    (data / 'inputmethod').mkdir()
    shutil.copy2(ROOT / 'data/atokx3-addon.conf', data / 'addon/atokx3.conf')
    shutil.copy2(ROOT / 'data/atokx3-inputmethod.conf', data / 'inputmethod/atokx3.conf')
    shutil.copy2(addon, addon_dir / 'atokx3.so')
    xauth = private / 'Xauthority'
    xauth.touch(mode=0o600)
    label = f'dicut-xim-{time.strftime("%Y%m%d-%H%M%S")}-{uuid.uuid4().hex[:6]}'
    session = Path(tempfile.mkdtemp(prefix='atok-gui-', dir='/tmp/opencode'))
    os.chmod(session, 0o700)
    (session / 'ipc').mkdir(mode=0o700)
    (session / 'config').mkdir(mode=0o700)
    (session / 'data/addon').mkdir(parents=True, mode=0o700)
    (session / 'data/inputmethod').mkdir(mode=0o700)
    (session / 'addon').mkdir(mode=0o700)
    (session / 'backup').mkdir(mode=0o700)
    (session / 'backup/original-path').write_text('isolated bootstrap; no host configuration copied\n')
    shutil.copy2(addon, session / 'addon/atokx3.so')
    shutil.copy2(ROOT / 'data/atokx3-addon.conf', session / 'data/addon/atokx3.conf')
    shutil.copy2(ROOT / 'data/atokx3-inputmethod.conf', session / 'data/inputmethod/atokx3.conf')

    (private / 'fcitx-start.sh').write_text(
        '#!/bin/sh\nset -eu\n'
        'export HOME=/tmp/home FCITX_CONFIG_HOME=/private/config FCITX_DATA_HOME=/private/data '
        'FCITX_ADDON_DIRS=/private/addon:/usr/lib/x86_64-linux-gnu/fcitx5 '
        'XDG_RUNTIME_DIR=/private/runtime DISPLAY=:99 XAUTHORITY=/private/Xauthority '
        'XMODIFIERS=@im=fcitx GTK_IM_MODULE=xim '
        'ATOK_FCITX_ALLOW_ISOLATED=1 ATOK_FCITX_SOCKET=/private/proxy.sock '
        'ATOK_AUX_SOCKET=/ipc/aux.sock ATOK_DICUT_ALLOW_INITIAL_VIEW=1 '
        f'ATOK_DICUT_STAGE=/stage ATOK_DICUT_LAUNCHER=/work/tools/gui/dicut.py '
        f'ATOK_DICUT_SESSION={session} ATOK_DICUT_PYTHON=/usr/bin/python3 '
        'ATOK_DICUT_BUILD_DIR=/stage/propertyaux\n'
        'printf "BOOT phase=fcitx display=%s socket=%s aux=%s\\n" "$DISPLAY" "$ATOK_FCITX_SOCKET" "$ATOK_AUX_SOCKET" >&2\n'
        'exec dbus-run-session -- sh -c \'\n'
        'fcitx5 --replace --verbose=default=5 & daemon=$!\n'
        'for i in $(seq 1 80); do\n'
        '  fcitx5-remote --check >/dev/null 2>&1 && break\n'
        '  kill -0 "$daemon" 2>/dev/null || exit 1\n'
        '  sleep .1\n'
        'done\n'
        'for i in $(seq 1 600); do\n'
        '  test -f /private/prime.focus.ready && break\n'
        '  kill -0 "$daemon" 2>/dev/null || exit 1\n'
        '  sleep .1\n'
        'done\n'
        'test -f /private/prime.focus.ready || { echo "prime focus readiness timed out" >&2; exit 2; }\n'
        'fcitx5-remote -o\n'
        'fcitx5-remote -s atokx3\n'
        'selected=$(fcitx5-remote -n)\n'
        'printf "FCITX_XIM selected=%s\\n" "$selected" >&2\n'
        'if test "$selected" != atokx3; then printf "selected=%s\\n" "$selected" >/private/activation.failed.tmp; mv /private/activation.failed.tmp /private/activation.failed; exit 3; fi\n'
        'printf "%s\\n" "$selected" >/private/activated.ready.tmp\n'
        'mv /private/activated.ready.tmp /private/activated.ready\n'
        'while :; do\n'
        '  test -f /private/fcitx.stop && break\n'
        '  if test -f /private/dicut.select; then\n'
        '    rm -f /private/dicut.select\n'
        '    fcitx5-remote -o\n'
        '    fcitx5-remote -s atokx3\n'
        '    selected=$(fcitx5-remote -n)\n'
        '    printf "FCITX_DICUT selected=%s\\n" "$selected" >&2\n'
        '    if test "$selected" = atokx3; then printf "%s\\n" "$selected" >/private/dicut.activated.ready.tmp; mv /private/dicut.activated.ready.tmp /private/dicut.activated.ready; else printf "selected=%s\\n" "$selected" >/private/activation.failed.tmp; mv /private/activation.failed.tmp /private/activation.failed; exit 5; fi\n'
        '  fi\n'
        '  if test -f /private/entry.select; then\n'
        '    rm -f /private/entry.select\n'
        '    fcitx5-remote -o\n'
        '    fcitx5-remote -s atokx3\n'
        '    selected=$(fcitx5-remote -n)\n'
        '    printf "FCITX_ENTRY selected=%s\\n" "$selected" >&2\n'
        '    if test "$selected" = atokx3; then printf "%s\\n" "$selected" >/private/entry.activated.ready.tmp; mv /private/entry.activated.ready.tmp /private/entry.activated.ready; else printf "selected=%s\\n" "$selected" >/private/activation.failed.tmp; mv /private/activation.failed.tmp /private/activation.failed; exit 6; fi\n'
        '  fi\n'
        '  kill -0 "$daemon" 2>/dev/null || exit 4\n'
        '  sleep .1\n'
        'done\n'
        'fcitx5-remote -e\n'
        'wait "$daemon"\n'
        '\'\n', encoding='utf-8')
    os.chmod(private / 'fcitx-start.sh', 0o500)
    (private / 'gui.sh').write_text(gui_script(), encoding='utf-8')
    os.chmod(private / 'gui.sh', 0o500)

    xvfb_log = (output / 'xvfb.log').open('wb')
    fcitx_log = (output / 'fcitx.log').open('wb')
    gui_log = (output / 'gui-container.log').open('wb')
    xvfb = fcitx = gui = proxy = None
    gui_name = 'atok-dicut-xim-' + uuid.uuid4().hex[:12]
    with ExitStack() as stack:
        try:
            # Worker context retains its original Docker security/store policy.
            with check_worker.worker(label, expected_exit=0, allow_dicut_initial_view=True,
                                     worker_binary=stage / 'worker/atok-worker') as worker_path, \
                    WorkerProxy(worker_path, private / 'proxy.sock') as proxy:
                proxy_path = private / 'proxy.sock'
                xvfb_command = ['docker', 'run', '--rm', '--init', '--pull=never', '--network=none',
                                '--user=1000:1000', '--read-only', '--cap-drop=ALL',
                                '--security-opt=no-new-privileges', '--pids-limit=16',
                                '--tmpfs=/tmp:rw,nosuid,nodev,size=8m,uid=1000,gid=1000',
                                '--mount', f'type=bind,source={xdir},target=/tmp/.X11-unix',
                                os.environ.get('ATOK_DICUT_XVFB_IMAGE', 'atok-dicut-xvfb:trixie'),
                                'sh', '-c', 'exec Xvfb :99 -screen 0 1280x900x24 -nolisten tcp -ac']
                xvfb = subprocess.Popen(xvfb_command, stdout=xvfb_log, stderr=subprocess.STDOUT)
                wait_for(lambda: (xdir / 'X99').exists(), 20, 'private Xvfb socket', output / 'xvfb.log', xvfb)

                fcitx_command = [
                    'docker', 'run', '--rm', '--init', '--pull=never', '--network=none',
                    '--user=1000:1000', '--read-only', '--cap-drop=ALL',
                    '--security-opt=no-new-privileges', '--pids-limit=48', '--memory=512m',
                    '--tmpfs=/tmp:rw,nosuid,nodev,size=16m,uid=1000,gid=1000',
                    '--tmpfs=/tmp/home:rw,nosuid,nodev,size=8m,uid=1000,gid=1000',
                    '--mount', f'type=bind,source={xdir},target=/tmp/.X11-unix',
                    '--mount', f'type=bind,source={private},target=/private',
                    '--mount', f'type=bind,source={session / "ipc"},target=/ipc',
                    '--mount', f'type=bind,source={stage},target=/stage,readonly',
                    '--mount', f'type=bind,source={ROOT},target=/work,readonly',
                    '--mount', f'type=bind,source={session},target={session},readonly',
                    '--env=DISPLAY=:99', '--env=LANG=C.UTF-8',
                    '--env=ATOK_FCITX_TRACE_LIFECYCLE=1',
                    os.environ.get('ATOK_FCITX5_IMAGE', 'atok-x3-fcitx5:resolute-dicut-xim'),
                    'sh', '/private/fcitx-start.sh']
                fcitx = subprocess.Popen(fcitx_command, stdout=fcitx_log, stderr=subprocess.STDOUT)
                wait_for(lambda: fcitx.poll() is not None or fcitx_log_size(fcitx_log) > 0,
                         15, 'Fcitx startup log', output / 'fcitx.log', fcitx)
                wait_for(lambda: all(marker in read_text(output / 'fcitx.log') for marker in
                                     ('Loaded addon xcb', 'Loaded addon xim',
                                      'Loaded addon dbusfrontend', 'Loaded addon atokx3')),
                         max(10, args.startup_seconds + 6), 'real Fcitx addons', output / 'fcitx.log', fcitx)

                gui_script_path = private / 'gui.sh'
                external = Path(os.environ.get('ATOK_EXTERNAL_DIR', '')).expanduser().resolve(strict=True)
                bridge = stage / 'propertyaux'
                gui_image = os.environ.get('ATOK_DICUT_GUI_IMAGE', 'atok-dicut-ui-xim:trixie')
                gui_command = [
                    'docker', 'run', '--rm', '--init', '--pull=never', '--name', gui_name,
                    '--network=none', '--read-only', '--cap-drop=ALL',
                    '--security-opt=no-new-privileges', '--pids-limit=32', '--memory=512m',
                    '--user=1000:1000', '--ulimit=core=0',
                    '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000',
                    '--tmpfs=/tmp/home:rw,nosuid,nodev,size=8m,uid=1000,gid=1000',
                    '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700',
                    '--env=HOME=/tmp/home', '--env=LANG=C.UTF-8', '--env=DISPLAY=:99',
                    '--env=GTK_IM_MODULE=xim', '--env=XMODIFIERS=@im=fcitx',
                    '--env=ATOK_AUX_SOCKET=/ipc/aux.sock', '--env=ATOK_AUX_TOOL=DicUTAux',
                    '--env=ATOK_DICUT_ALLOW_INITIAL_VIEW=1', '--env=ATOK_XIM_READBACK_JSON=/evidence/readback.json',
                    '--env=ATOK_IPC_DIAG=1',
                    '--env=LD_LIBRARY_PATH=/bridge:/opt/atokx3/lib/client:/legacy/usr/lib/i386-linux-gnu:/legacy/usr/lib:/product/usr/lib',
                    '--mount', f'type=bind,source={external / "root/opt/atokx3"},target=/opt/atokx3,readonly',
                    '--mount', f'type=bind,source={external / "root/etc/opt/atokx3"},target=/etc/opt/atokx3,readonly',
                    '--mount', f'type=bind,source={external / "root"},target=/product,readonly',
                    '--mount', f'type=bind,source={bridge},target=/bridge,readonly',
                    '--mount', f'type=bind,source={session / "ipc"},target=/ipc,readonly',
                    '--mount', f'type=bind,source={xauth},target=/run/dicut/Xauthority,readonly',
                    '--mount', f'type=bind,source={xdir},target=/tmp/.X11-unix,readonly',
                    '--mount', f'type=bind,source={output},target=/evidence',
                    '--mount', f'type=bind,source={gui_script_path},target=/bootstrap/gui.sh,readonly',
                    '--entrypoint=/bridge/propertyaux-launcher', gui_image,
                    '/bin/bash', '-c', 'exec /bin/bash /bootstrap/gui.sh']
                gui = subprocess.Popen(gui_command, stdout=gui_log, stderr=subprocess.STDOUT)
                wait_for(lambda: (private / 'activated.ready').is_file() or
                                 (private / 'activation.failed').is_file(), 70,
                         'Fcitx input method activation after XIM focus', output / 'fcitx.log', fcitx)
                if (private / 'activation.failed').exists():
                    raise RuntimeError(read_text(private / 'activation.failed'))
                activated = read_text(private / 'activated.ready').strip()
                if activated != 'atokx3':
                    raise RuntimeError(f'Fcitx selected an unexpected input method: {activated!r}')
                wait_for(lambda: normal_engine_session_ready(proxy.events), 12,
                         'worker normal CREATE/FOCUS/DONE for focused XIM client')
                ready_tmp = private / 'engine.ready.tmp'
                ready_tmp.write_text('normal CREATE/FOCUS/DONE verified\n', encoding='utf-8')
                os.replace(ready_tmp, private / 'engine.ready')
                wait_for(lambda: (output / 'window.json').is_file(), 45,
                         'genuine DicUT IsViewable window', output / 'gui-container.log', gui)
                window = json.loads((output / 'window.json').read_text(encoding='utf-8'))
                if window.get('window_map_state') != 'IsViewable':
                    raise RuntimeError(f'DicUT window did not map: {window}')
                wait_for(lambda: (private / 'dicut.focus.ready').is_file(), 8,
                         'DicUT XIM window focus', output / 'gui-container.log', gui)
                focus_count = completed_focus_count(proxy.events)
                select_tmp = private / 'dicut.select.tmp'
                select_tmp.write_text('select atokx3 in focused DicUT XIM context\n', encoding='utf-8')
                os.replace(select_tmp, private / 'dicut.select')
                wait_for(lambda: (private / 'dicut.activated.ready').is_file() or
                                 (private / 'activation.failed').is_file(), 12,
                         'atokx3 activation in DicUT XIM context', output / 'fcitx.log', fcitx)
                if (private / 'activation.failed').exists():
                    raise RuntimeError(read_text(private / 'activation.failed'))
                wait_for(lambda: completed_focus_count(proxy.events) > focus_count, 8,
                         'DicUT XIM worker FOCUS/DONE after input-method selection')
                summary.update({
                    'phase': 'real_gui_bootstrap_only', 'real_gui': True, 'real_le': True,
                    'real_fcitx_engine': normal_engine_session_ready(proxy.events),
                    'normal_engine_session_ready': normal_engine_session_ready(proxy.events),
                    'fresh_tmpfs': True, 'product_readonly': True,
                    'gui_aux_role_alive': proxy_role_alive(proxy.events),
                    'window_map_state': window['window_map_state'],
                    'window_width': window['window_width'], 'window_height': window['window_height'],
                    'blocked_reason': 'Genuine DicUT is viewable through isolated Fcitx/XIM and the fresh worker. Input injection was not requested or was not eligible.',
                })
                atomic_json(output / 'summary.json', summary)

                if args.try_input:
                    # Bring up DicUT's genuine registration page, then focus its
                    # word GtkEntry. This is ordinary XTest mouse/keyboard input;
                    # widget state is still read only through the GTK observer.
                    window_id = window['window_id']
                    run_capture(['docker', 'exec', '--user=1000:1000', gui_name,
                                 'xdotool', 'windowfocus', '--sync', window_id])
                    click_points = ((window['window_x'] + 609, window['window_y'] + 24),
                                    (window['window_x'] + 304, window['window_y'] + 176))
                    for x, y in click_points:
                        run_capture(['docker', 'exec', '--user=1000:1000', gui_name,
                                     'xdotool', 'mousemove', '--sync', str(x), str(y), 'click', '1'])
                        time.sleep(.5)
                    entry_focus_count = completed_focus_count(proxy.events)
                    select_tmp = private / 'entry.select.tmp'
                    select_tmp.write_text('select atokx3 for focused registration entry\n', encoding='utf-8')
                    os.replace(select_tmp, private / 'entry.select')
                    wait_for(lambda: (private / 'entry.activated.ready').is_file(), 8,
                             'atokx3 active in focused GTK entry XIM context', output / 'fcitx.log', fcitx)
                    wait_for(lambda: completed_focus_count(proxy.events) > entry_focus_count, 8,
                             'GTK entry XIM worker FOCUS/DONE')
                    wait_for(lambda: read_readback(output / 'readback.json').get('entries'), 5,
                             'focused GTK registration GtkEntry readback')
                    before = read_readback(output / 'readback.json')
                    focused = before.get('entries', [])
                    if focused and focused[0].get('text', None) == '':
                        summary['entry_text_before_input'] = ''
                        summary['input_injection'] = 'XTest_key_events'
                        atomic_json(output / 'summary.json', summary)
                        run_capture(['docker', 'exec', '--user=1000:1000', gui_name,
                                     'xdotool', 'key', '--clearmodifiers', 'a'])
                        try:
                            wait_for(lambda: any(e.get('snapshot', {}).get('preedit') == 'あ'
                                                for e in proxy.events), 6, 'worker preedit あ')
                        except TimeoutError:
                            summary['blocked_reason'] = 'XTest a reached the focused GTK entry path, but no worker SNAPSHOT with preedit あ was observed; Space/Return were withheld.'
                        else:
                            time.sleep(.4)
                            for key in ('space', 'Return'):
                                run_capture(['docker', 'exec', '--user=1000:1000', gui_name,
                                             'xdotool', 'key', '--clearmodifiers', key])
                                time.sleep(.4)
                            wait_for(lambda: any(e.get('direction') == 'worker_to_client' and e.get('type') == 102
                                                 for e in proxy.events), 8, 'LE commit through worker proxy')
                            wait_for(lambda: read_readback(output / 'readback.json').get('entries', [{}])[0].get('text')
                                                 != '', 4, 'GTK entry commit readback')
                    else:
                        summary['blocked_reason'] = 'GTK observer did not report a focused empty GtkEntry after ordinary registration-tab/word-field clicks; no key events were injected.'

                snapshots = [e for e in proxy.events if e.get('snapshot')]
                commits = [e.get('text', '') for e in proxy.events
                           if e.get('direction') == 'worker_to_client' and e.get('type') == 102]
                summary['gui_aux_role_alive'] = proxy_role_alive(proxy.events)
                summary['worker_key_request_count'] = sum(
                    1 for e in proxy.events if e.get('direction') == 'client_to_worker' and e.get('type') == 3)
                summary['worker_key_events'] = [
                    e['key'] for e in proxy.events
                    if e.get('direction') == 'client_to_worker' and e.get('type') == 3 and 'key' in e
                ]
                summary['proxy_snapshot_count'] = sum(
                    1 for e in proxy.events
                    if e.get('direction') == 'worker_to_client' and e.get('type') == 101
                    and 'snapshot' in e
                )
                summary['proxy_decode_errors'] = [
                    {'type': e.get('type'), 'request': e.get('request'), 'error': e.get('decode_error')}
                    for e in proxy.events if 'decode_error' in e
                ]
                summary['typed_preedit'] = next((e['snapshot']['preedit'] for e in snapshots
                                                 if e['snapshot'].get('preedit') == 'あ'), None)
                summary['commits'] = commits
                summary['commit_source'] = 'LE_IMM_COMMIT' if commits else None
                if commits:
                    summary['entry_text_after_commit'] = read_readback(output / 'readback.json').get('entries', [{}])[0].get('text')
                    summary['blocked_reason'] = 'Waiting for application close and isolated Fcitx shutdown.'
                atomic_json(output / 'proxy-events.json', proxy.events)
                atomic_json(output / 'summary.json', summary)
                print(f"XIM input/commit observed; completing isolated shutdown; evidence: {output}")
                if gui is not None and gui.poll() is None:
                    window_id = None
                    try:
                        window_id = json.loads((output / 'window.json').read_text(encoding='utf-8')).get('window_id')
                    except (OSError, json.JSONDecodeError):
                        pass
                    if window_id:
                        (private / 'gui-close.request').write_text('WM_DELETE_WINDOW_event\n', encoding='utf-8')
                        wait_for(lambda: (private / 'close-wm.ready').is_file(), 8,
                                 'private window manager before normal close', output / 'gui-container.log', gui)
                        delete_result = subprocess.run(
                            ['docker', 'exec', '--user=1000:1000', gui_name,
                             'xdotool', 'windowclose', window_id], check=False,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=10, text=True)
                        atomic_json(output / 'windowclose-result.json', {
                            'target_window_id': window_id,
                            'exit_status': delete_result.returncode,
                            'output': delete_result.stdout,
                        })
                    try:
                        wait_for(lambda: (output / 'gui-close.json').is_file(), 6,
                                 'DicUT WM_DELETE_WINDOW close', output / 'gui-container.log', gui)
                        close_info = json.loads((output / 'gui-close.json').read_text(encoding='utf-8'))
                        if close_info.get('method') == 'WM_DELETE_WINDOW_event':
                            gui_exit = gui.wait(timeout=8)
                            summary['gui_close_method'] = 'WM_DELETE_WINDOW_event'
                            summary['gui_process_exited'] = True
                            summary['gui_container_exit_status'] = gui_exit
                            summary['product_exit_status'] = close_info.get('product_exit_status')
                        else:
                            summary['gui_close_method'] = close_info.get('method', 'unrequested_exit')
                    except (RuntimeError, TimeoutError, subprocess.TimeoutExpired):
                        summary['gui_close_method'] = 'not_closed'
                gui_closed_normally = (
                    summary.get('gui_close_method') in ('Escape_key_event', 'WM_DELETE_WINDOW_event')
                    and summary.get('gui_process_exited')
                )
                if gui_closed_normally:
                    time.sleep(2)
                    summary['fcitx_alive_after_gui_close'] = fcitx is not None and fcitx.poll() is None
                else:
                    summary['fcitx_alive_after_gui_close'] = False
                atomic_json(output / 'summary.json', summary)
                if fcitx is not None and fcitx.poll() is None:
                    stop_tmp = private / 'fcitx.stop.tmp'
                    stop_tmp.write_text('normal test-session shutdown\n', encoding='utf-8')
                    os.replace(stop_tmp, private / 'fcitx.stop')
                    try:
                        fcitx.wait(timeout=12)
                    except subprocess.TimeoutExpired:
                        summary['fcitx_normal_shutdown'] = False
                    else:
                        summary['fcitx_normal_shutdown'] = True
                else:
                    summary['fcitx_normal_shutdown'] = False
                atomic_json(output / 'summary.json', summary)
        finally:
            for proc, name in ((gui, gui_name), (fcitx, None), (xvfb, None)):
                if proc is not None and proc.poll() is None:
                    if name:
                        subprocess.run(['docker', 'stop', '--time=2', name], check=False,
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=15)
                    proc.terminate()
                    try:
                        proc.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        proc.kill()
                        proc.wait()
            xvfb_log.close()
            fcitx_log.close()
            gui_log.close()
            try:
                source_log = ROOT / 'build/ipc' / f'{label}.log'
                if source_log.is_file():
                    shutil.copy2(source_log, output / 'worker.log')
            except OSError:
                pass
            worker_match = re.search(r'IPC_DIAG stage=disconnect .*?result=(-?\d+)',
                                     read_text(output / 'worker.log'))
            summary['worker_eof_status'] = int(worker_match.group(1)) if worker_match else None
            if proxy is not None:
                atomic_json(output / 'proxy-events.json', proxy.events)
            if summary.get('gui_close_method') not in ('Escape_key_event', 'WM_DELETE_WINDOW_event') or not summary.get('gui_process_exited'):
                summary['phase'] = 'blocked'
            elif (summary.get('typed_preedit') == 'あ' and summary.get('commit_source') == 'LE_IMM_COMMIT'
                  and len(summary.get('commits', [])) == 1
                  and summary.get('entry_text_after_commit') == summary['commits'][0]
                  and summary.get('fcitx_alive_after_gui_close') is True
                  and summary.get('fcitx_normal_shutdown') is True
                  and summary.get('worker_eof_status') == 0):
                summary['phase'] = 'xim_input_end_to_end_pass'
                summary['blocked_reason'] = ''
            atomic_json(output / 'summary.json', summary)


def fcitx_log_size(stream):
    stream.flush()
    try:
        return stream.tell()
    except OSError:
        return 0


def read_text(path):
    try:
        return path.read_text(errors='replace')
    except OSError:
        return ''


def read_readback(path):
    try:
        return json.loads(path.read_text(encoding='utf-8'))
    except (OSError, json.JSONDecodeError):
        return {}


def proxy_role_alive(events):
    create = any(e.get('direction') == 'client_to_worker' and e.get('type') == 12 for e in events)
    done = any(e.get('direction') == 'worker_to_client' and e.get('type') == 105 for e in events)
    initial = any(e.get('direction') == 'client_to_worker' and e.get('type') == 13 for e in events)
    return create and done and initial


def normal_engine_session_ready(events):
    """Require a completed normal CREATE and FOCUS transaction for the XIM client."""
    completed = {
        event.get('request')
        for event in events
        if event.get('direction') == 'worker_to_client' and event.get('type') == 105
    }
    requests = [
        event for event in events
        if event.get('direction') == 'client_to_worker'
        and event.get('type') in (1, 2)
        and event.get('request') in completed
    ]
    created = {event.get('session') for event in requests if event.get('type') == 1}
    focused = {event.get('session') for event in requests if event.get('type') == 2}
    return bool(created & focused)


def completed_focus_count(events):
    completed = {
        event.get('request')
        for event in events
        if event.get('direction') == 'worker_to_client' and event.get('type') == 105
    }
    return sum(
        1 for event in events
        if event.get('direction') == 'client_to_worker' and event.get('type') == 2
        and event.get('request') in completed
    )


if __name__ == '__main__':
    main()
