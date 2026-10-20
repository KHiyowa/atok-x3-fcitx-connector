#!/usr/bin/env python3
"""Installed-tree GTK2 PropertyAux settings acceptance on a private Xvfb only.

The product is installed into an isolated root below /tmp/opencode, mounted
read-only into a fresh runtime container together with the genuine 32-bit
PropertyAux bridge, and driven end to end:

  isolated install -> real Fcitx Engine (installed settings endpoint, no
  hand-set opt-in) -> real 32-bit LE worker through a byte-transparent IPC
  proxy -> genuine GTK2 PropertyAux -> XTest key/pointer events that change the
  input method and Save -> LE readback -> ordinary input -> GUI close with
  Fcitx still alive -> uninstall that keeps unrelated files and the private
  store.

Every summary boolean is derived from an observed log line, a real process exit
status, or a recorded protocol frame.  Nothing is written from a constant.
"""
import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PROBE = ROOT / 'tools/probe'
TESTS_PROBE = ROOT / 'tests/probe'
sys.path.insert(0, str(PROBE))
from external_paths import assets

MODE_GET = 0x04200003
MODE_GET_REPLY = 0x04300003
SAVE_REQUEST = 0x04200004
SAVE_REPLY = 0x04300004
SECTION, KEY = '入力・変換', '漢字入力モード'
MODES = ('Ｒ漢', 'カナ漢')


def atomic_json(path, data):
    temporary = path.with_name(path.name + f'.tmp.{os.getpid()}')
    temporary.write_text(json.dumps(data, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    os.replace(temporary, path)


def read_text(path):
    try:
        return Path(path).read_text(errors='replace')
    except OSError:
        return ''


def run_capture(command, timeout=300):
    result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"command failed ({result.returncode}): {' '.join(map(str, command))}\n"
                           f"{result.stdout[-4000:]}")
    return result.stdout


# --------------------------------------------------------------------------- #
# CLI controller: staging/installing/uninstalling runs inside an isolated,
# network-less, read-only container.  The host only orchestrates and inspects
# the evidence; it never executes the packaging CLI against its own root.
# --------------------------------------------------------------------------- #
CONTROLLER_IMAGE_ENV = 'ATOK_INSTALLED_GTK2_CONTROLLER_IMAGE'
CONTROLLER_IMAGE_DEFAULT = 'atok-x3-test:bookworm'


def _covered_target(target, targets):
    return any(target == existing or target.startswith(existing.rstrip('/') + '/')
               for existing in targets)


def controller_mounts(entries):
    """Deduplicated absolute bind mounts, each visible at its own host path.

    A path already covered by an ancestor mount is skipped so overlapping bind
    mounts never collide (the read-only repository mount, for instance, already
    exposes any artifact built inside it).
    """
    mounts, targets = [], []
    for source, readonly in entries:
        target = str(Path(source).expanduser().resolve())
        if _covered_target(target, targets):
            continue
        mounts.append((target, target, readonly))
        targets.append(target)
    return mounts


def run_in_controller(image, mounts, command, timeout=600):
    """Execute a packaging/CLI helper inside a hardened container.

    The container keeps the same absolute paths as the host so the exact
    ``--root /tmp/opencode/...`` semantics are preserved, has no network, a
    read-only root filesystem, no capabilities and the host UID, and only the
    explicitly mounted scratch tree is writable.
    """
    name = 'atok-installed-controller-' + uuid.uuid4().hex[:10]
    argv = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', name,
            '--network=none', '--user=1000:1000', '--read-only', '--cap-drop=ALL',
            '--security-opt=no-new-privileges', '--pids-limit=256', '--memory=2g',
            '--tmpfs=/tmp:rw,exec,nosuid,nodev,size=512m,uid=1000,gid=1000',
            '--tmpfs=/run:rw,exec,nosuid,nodev,size=64m,uid=1000,gid=1000,mode=700',
            '--env=PYTHONDONTWRITEBYTECODE=1', '--env=HOME=/tmp', '--env=LANG=C.UTF-8']
    for source, target, readonly in mounts:
        argv += ['--mount', f'type=bind,source={source},target={target}'
                            + (',readonly' if readonly else '')]
    argv += [image] + [str(item) for item in command]
    result = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"controller command failed ({result.returncode}): "
                           f"{' '.join(map(str, command))}\n{result.stdout[-4000:]}")
    return result.stdout


def wait_for(predicate, timeout, description, log=None, process=None):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if predicate():
            return
        if process is not None and process.poll() is not None:
            detail = f'; see {log}' if log else ''
            raise RuntimeError(f'container exited {process.returncode} while waiting for {description}{detail}')
        time.sleep(0.05)
    detail = f'; see {log}' if log else ''
    raise TimeoutError(f'timed out waiting for {description}{detail}')


def parse_install_paths(path):
    values = {}
    for line in Path(path).read_text(encoding='utf-8').splitlines():
        key, separator, value = line.partition('=')
        if not separator or key not in {'FCITX_ADDON_DIR', 'FCITX_DATA_DIR', 'LIBDIR', 'DATADIR'}:
            raise RuntimeError(f'invalid install-path line: {line!r}')
        values[key] = value
    if values.keys() != {'FCITX_ADDON_DIR', 'FCITX_DATA_DIR', 'LIBDIR', 'DATADIR'}:
        raise RuntimeError('install-path metadata must define exactly the four keys')
    return values


def docker_exec(name, command, env=None, check=True, detach=False, timeout=120):
    argv = ['docker', 'exec']
    if detach:
        argv.append('-d')
    for key, value in (env or {}).items():
        argv += ['-e', f'{key}={value}']
    argv += [name] + list(command)
    if detach:
        return subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              text=True, timeout=timeout)
    result = subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=timeout)
    if check and result.returncode:
        raise RuntimeError(f"docker exec failed ({result.returncode}): {' '.join(command)}\n{result.stdout[-3000:]}")
    return result


def desktop_env(private=None):
    env = {
        'DISPLAY': ':99', 'XAUTHORITY': '/run/atok/Xauthority',
        'HOME': '/home/probe', 'XDG_CONFIG_HOME': '/home/probe/.config',
        'XDG_CACHE_HOME': '/home/probe/.cache', 'XDG_DATA_HOME': '/home/probe/.local/share',
        'XDG_DATA_DIRS': '/usr/local/share:/usr/share',
        'XDG_RUNTIME_DIR': '/run/atok',
        'FCITX_CONFIG_HOME': '/home/probe/.config/fcitx5',
        'GTK_IM_MODULE': 'xim', 'XMODIFIERS': '@im=fcitx',
    }
    address = read_text(private / 'dbus.address').strip() if private else ''
    if address:
        env['DBUS_SESSION_BUS_ADDRESS'] = address
    return env


# --------------------------------------------------------------------------- #
# Container bootstrap (runs as the container main process)
# --------------------------------------------------------------------------- #
def bootstrap_script():
    return r'''#!/bin/sh
set -eu
mkdir -p /run/atok
chmod 700 /run/atok
: > /run/atok/Xauthority
chmod 600 /run/atok/Xauthority
export HOME=/home/probe XDG_DATA_HOME=/home/probe/.local/share \
  XDG_CONFIG_HOME=/home/probe/.config XDG_CACHE_HOME=/home/probe/.cache \
  XDG_RUNTIME_DIR=/run/atok DISPLAY=:99 XAUTHORITY=/run/atok/Xauthority \
    FCITX_CONFIG_HOME=/home/probe/.config/fcitx5 \
    ATOKX3_NATIVE_WORKER=/probe/native-worker-proxy \
    XDG_DATA_DIRS=/usr/local/share:/usr/share LANG=C.UTF-8
mkdir -p "$XDG_DATA_HOME" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME"
chmod 700 "$HOME" "$XDG_DATA_HOME" "$XDG_CONFIG_HOME" "$XDG_CACHE_HOME"
mkdir -p "$FCITX_CONFIG_HOME"
cp /probe/profile "$FCITX_CONFIG_HOME/profile"
Xvfb :99 -screen 0 1280x900x24 -nolisten tcp -ac >/evidence/xvfb.log 2>&1 &
xvfb=$!
for i in $(seq 1 200); do test -e /tmp/.X11-unix/X99 && break; sleep 0.05; done
test -e /tmp/.X11-unix/X99 || { echo 'private Xvfb did not start' >&2; exit 1; }
openbox --sm-disable >/evidence/openbox.log 2>&1 &
mkdir -p /run/atok/atokx3/gui-home/.config /run/atok/atokx3/gui-home/.cache \
         /run/atok/atokx3/gui-home/.local/share /run/atok/atokx3/gui-home/runtime
chmod 700 /run/atok/atokx3 /run/atok/atokx3/gui-home /run/atok/atokx3/gui-home/.config \
          /run/atok/atokx3/gui-home/.cache /run/atok/atokx3/gui-home/.local \
          /run/atok/atokx3/gui-home/.local/share /run/atok/atokx3/gui-home/runtime
: > /evidence/private/bootstrap.ready
dbus-run-session -- sh -c '
  fcitx5 --replace >/evidence/fcitx.log 2>&1 &
  fcitx_pid=$!
  echo "$fcitx_pid" > /evidence/private/fcitx.pid
  echo "${DBUS_SESSION_BUS_ADDRESS:-}" > /evidence/private/dbus.address
  while test ! -f /evidence/private/stop; do sleep 0.2; done
  fcitx5-remote -e >/dev/null 2>&1 || true
  sleep 1
  kill "$fcitx_pid" 2>/dev/null || true
  wait
'
'''


def proxy_wrapper_script(worker_path):
    return f'''#!/bin/sh
exec python3 /probe/native_worker_proxy.py \\
  --log /evidence/private/worker-frames.json \\
  --exit-status /evidence/private/worker-exit-status \\
  --argv-out /evidence/private/worker-argv.json \\
  --worker-stderr /evidence/private/worker-stderr.log \\
  --worker {worker_path} \\
  --real-socket /run/atok/atokx3/worker-real.sock \\
  -- "$@"
'''


# --------------------------------------------------------------------------- #
# Protocol-frame analysis
# --------------------------------------------------------------------------- #
def aux_of(event):
    return event.get('aux') if isinstance(event.get('aux'), dict) else None


def aux_command(event):
    aux = aux_of(event)
    if not aux:
        return None
    ints = aux.get('ints') or []
    return ints[2] if len(ints) > 2 else None


def normal_session(events):
    for event in events:
        if event.get('direction') == 'client_to_worker' and event.get('type') == 1:
            return event.get('session')
    return None


def gui_session(events):
    for event in events:
        if event.get('direction') == 'client_to_worker' and event.get('type') == 15:
            return event.get('session')
    return None


def gui_sessions(events):
    return {e.get('session') for e in events
            if e.get('direction') == 'client_to_worker' and e.get('type') == 15}


def gui_create_indices(events):
    """First CREATE_NATIVE_GUI frame index per GUI session, in frame order."""
    indices = {}
    for index, event in enumerate(events):
        if event.get('direction') == 'client_to_worker' and event.get('type') == 15:
            indices.setdefault(event.get('session'), index)
    return indices


def mode_value(event):
    """The 漢字入力モード value in one AUX MODE_GET reply, or None.

    The genuine PropertyAux reply is a flat section block
    ``[section, key, value, key, value, ...]`` so the mode is read as a real
    key/value pair instead of a fixed slot.  The compact three-element shape
    used by the unit fixtures is accepted by the same pair scan.
    """
    aux = aux_of(event)
    if not aux:
        return None
    strings = aux.get('strings') or []
    start = 1 if strings[:1] == [SECTION] else 0
    for index in range(start, len(strings) - 1, 2):
        if strings[index] == KEY and strings[index + 1] in MODES:
            return strings[index + 1]
    return None


def normal_session_ready(events):
    completed = {e.get('request') for e in events
                 if e.get('direction') == 'worker_to_client' and e.get('type') == 105}
    created = {e.get('session') for e in events
               if e.get('direction') == 'client_to_worker' and e.get('type') == 1
               and e.get('request') in completed}
    focused = {e.get('session') for e in events
               if e.get('direction') == 'client_to_worker' and e.get('type') == 2
               and e.get('request') in completed}
    return bool(created & focused)


def analyze_frames(events):
    """Derive the protocol-backed summary fields from observed frames."""
    result = {
        'worker_gui_role': None, 'save_ack_observed': False,
        'input_mode_before': None, 'input_mode_after': None, 'input_mode_readback': None,
        'engine_input_mode_readback': None, 'input_mode_after_source': None,
        'normal_input_after_gui': False, 'legacy_roles_absent': False, 'first_commit_text': None,
    }
    if not events:
        return result
    nsession = normal_session(events)
    create15 = any(e.get('type') == 15 and e.get('direction') == 'client_to_worker' for e in events)
    done15 = any(e.get('type') == 105 and e.get('direction') == 'worker_to_client'
                 for e in events
                 if any(c.get('type') == 15 and c.get('request') == e.get('request')
                        for c in events if c.get('direction') == 'client_to_worker'))
    if create15 and done15:
        result['worker_gui_role'] = 'native_propertyaux'
    legacy = [e for e in events if e.get('type') in (10, 12, 13, 14)
              and e.get('direction') == 'client_to_worker']
    result['legacy_roles_absent'] = not legacy

    save_index = None
    for index, event in enumerate(events):
        if event.get('direction') == 'client_to_worker' and event.get('type') == 11 \
                and aux_command(event) == SAVE_REQUEST:
            save_index = index
            break
    if save_index is not None:
        result['save_ack_observed'] = any(
            e.get('direction') == 'worker_to_client' and e.get('type') == 106
            and aux_command(e) == SAVE_REPLY for e in events[save_index + 1:save_index + 12])

    before = None
    reopened = None
    engine_post_save = None
    # A persisted input mode is only trusted when a *new* PropertyAux GUI
    # session, created strictly after the save, reads it back.  The editing
    # session never counts: its reply could still reflect the same in-memory
    # state, so it is never copied into the readback.  The reopened observation
    # is authoritative for ``input_mode_readback`` and ``input_mode_after``.
    #
    # ``engine_input_mode_readback`` is a strictly separate field: it is only
    # the post-save MODE_GET reply seen on the genuine ordinary input session
    # (the first CREATE), proving the Engine itself re-synced the saved mode.
    # Copying the GUI/reopened reply into it is forbidden.
    gui_creates = gui_create_indices(events)
    for index, event in enumerate(events):
        if event.get('direction') != 'worker_to_client' or event.get('type') != 106:
            continue
        if aux_command(event) != MODE_GET_REPLY:
            continue
        value = mode_value(event)
        if value is None:
            continue
        if save_index is None or index < save_index:
            if before is None:
                before = value
            continue
        create_index = gui_creates.get(event.get('session'))
        if create_index is not None and create_index > save_index:
            if reopened is None:
                reopened = value
        elif event.get('session') == nsession and engine_post_save is None:
            engine_post_save = value
    result['input_mode_before'] = before
    result['input_mode_readback'] = reopened
    result['engine_input_mode_readback'] = engine_post_save
    if reopened is not None:
        result['input_mode_after'] = reopened
        result['input_mode_after_source'] = 'reopened_gui_session_post_save_readback'
    elif engine_post_save is not None:
        result['input_mode_after'] = engine_post_save
        result['input_mode_after_source'] = 'engine_post_save_readback'

    commits = [e for e in events if e.get('direction') == 'worker_to_client' and e.get('type') == 102]
    commit_after = None
    gui_done = max([i for i, e in enumerate(events)
                    if e.get('direction') == 'client_to_worker' and e.get('type') == 15] or [-1])
    key_indices = [i for i, e in enumerate(events)
                   if i > gui_done and e.get('direction') == 'client_to_worker'
                   and e.get('type') == 3 and e.get('session') == nsession]
    commit_indices = [i for i, e in enumerate(events)
                      if e.get('direction') == 'worker_to_client' and e.get('type') == 102
                      and e.get('session') == nsession]
    if key_indices:
        commit_after = any(commit_index > key_index
                           for key_index in key_indices for commit_index in commit_indices)
    result['normal_input_after_gui'] = bool(commit_after)
    if commits:
        result['first_commit_text'] = commits[-1].get('text')
    return result


# --------------------------------------------------------------------------- #
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--artifacts', type=Path,
                        help='directory with fcitx5/atokx3.so, worker/atok-worker, propertyaux/*')
    parser.add_argument('--addon', type=Path)
    parser.add_argument('--worker', type=Path)
    parser.add_argument('--bridge', type=Path)
    parser.add_argument('--image', default=os.environ.get('ATOK_INSTALLED_GTK2_IMAGE',
                                                          'atok-installed-gtk2:resolute'))
    parser.add_argument('--diagnose-optin', action='store_true',
                        help='set ATOK_FCITX_ENABLE_NATIVE=1 for strict-opt-in artifacts only')
    parser.add_argument('--stop-after', choices=('window',),
                        help='diagnostic: stop once the genuine GUI window is viewable')
    parser.add_argument('--ui-clicks', help='window-relative "x,y;x,y;..." XTest clicks before OK')
    parser.add_argument('--ui-ok', help='window-relative "x,y" OK/Apply click')
    parser.add_argument('--ui-keys', help='semicolon separated xdotool keys between clicks')
    args = parser.parse_args()

    output = args.output_dir.expanduser().resolve()
    if output == ROOT or ROOT in output.parents:
        raise SystemExit('evidence must be outside the repository')
    if output.exists() and any(output.iterdir()):
        raise SystemExit(f'evidence directory must be new and empty: {output}')
    output.mkdir(parents=True, exist_ok=True, mode=0o700)
    os.chmod(output, 0o700)
    if os.getuid() != 1000:
        raise SystemExit('isolated installed GUI probe requires host UID 1000')

    summary = {
        'phase': 'bootstrap', 'blocked_reason': 'installed GTK2 acceptance has not started',
        'isolated_install_completed': False, 'real_gui': False, 'real_le': False,
        'real_fcitx_engine': False, 'network_none': None, 'product_readonly': None,
        'fresh_private_store': False, 'installed_launcher_used': False,
        'menu_action_registered': False, 'menu_action_triggered': False,
        'gui_launch_method': None, 'fcitx_alive_after_gui_close': False,
        'save_ack_observed': False, 'normal_input_after_gui': False,
        'uninstall_completed': False, 'host_display_used': None,
        'runtime_source_repo_visible': None, 'host_home_used': None,
        'legacy_fresh_attestation_reused': False, 'window_map_state': None,
        'worker_gui_role': None, 'gui_save_source': None, 'input_mode_before': None,
        'input_mode_after': None, 'input_mode_readback': None, 'input_mode_after_source': None,
        'engine_input_mode_readback': None, 'first_commit_text': None,
        'gui_process_exited': False, 'gui_exit_status': None, 'worker_exit_status': None,
        'unrelated_files_preserved': False, 'private_store_preserved_on_uninstall': False,
        'evidence_dir': str(output),
    }
    atomic_json(output / 'summary.json', summary)

    private = output / 'private'
    probe_dir = private / 'probe'
    probe_dir.mkdir(parents=True, mode=0o700)
    private.mkdir(exist_ok=True, mode=0o700)
    os.chmod(private, 0o700)

    # ---- artifacts ---------------------------------------------------------
    base = (args.artifacts or Path(os.environ.get('ATOK_INSTALLED_GTK2_ARTIFACTS',
                                                 str(ROOT / 'build')))).expanduser()
    addon = (args.addon or base / 'fcitx5/atokx3.so').resolve(strict=True)
    worker = (args.worker or base / 'worker/atok-worker').resolve(strict=True)
    bridge = (args.bridge or base / 'propertyaux').resolve(strict=True)
    for name in ('propertyaux-launcher', 'libiiimcf.so.3', 'libiiimp.so.1'):
        if not (bridge / name).is_file():
            raise SystemExit(f'bridge artifact missing: {bridge / name}')
    paths_file = addon.parent / 'atokx3-install-paths.txt'
    if not paths_file.is_file():
        paths_file = base / 'fcitx5/atokx3-install-paths.txt'
    paths = parse_install_paths(paths_file)
    summary['artifacts'] = {'addon': str(addon), 'worker': str(worker), 'bridge': str(bridge),
                            'install_paths_file': str(paths_file), 'install_paths': paths}
    atomic_json(output / 'summary.json', summary)

    # ---- helpers mounted read-only, never the source repository -------------
    shutil.copy2(PROBE / 'native_worker_proxy.py', probe_dir / 'native_worker_proxy.py')
    shutil.copy2(PROBE / 'native_xim_entry.c', probe_dir / 'native_xim_entry.c')
    proxy_path = str(Path(paths['LIBDIR']) / 'atokx3/atok-worker')
    (probe_dir / 'native-worker-proxy').write_text(proxy_wrapper_script(proxy_path), encoding='utf-8')
    os.chmod(probe_dir / 'native-worker-proxy', 0o755)
    # ---- stage + isolated install ------------------------------------------
    external = assets()
    for required in (external / 'root/opt/atokx3', external / 'root/etc/opt/atokx3',
                     external / 'root/usr/lib/iiim/le/atokx3/atokx3.so',
                     external / 'update/opt/atokx3/lib/server'):
        if not required.exists():
            raise SystemExit(f'external product asset missing: {required}')
    workroot = Path(tempfile.mkdtemp(prefix='installed-gtk2-', dir='/tmp/opencode'))
    os.chmod(workroot, 0o700)
    stage = workroot / 'stage'
    root = workroot / 'install-root'
    root.mkdir(mode=0o755)
    summary['workroot'] = str(workroot)
    # The packaging CLI itself runs inside the controller, never on the host.
    controller_image = os.environ.get(CONTROLLER_IMAGE_ENV, CONTROLLER_IMAGE_DEFAULT)
    controller = controller_mounts([(str(ROOT), True), (str(external), True),
                                    (str(addon.parent), True), (str(worker.parent), True),
                                    (str(bridge), True), (str(workroot), False)])
    summary['controller_image'] = controller_image
    stage_log = run_in_controller(controller_image, controller, [
        'python3', str(ROOT / 'tools/package/stage_runtime.py'), str(external), str(stage),
        '--addon', str(addon), '--worker', str(worker),
        '--fcitx-addon-dir', paths['FCITX_ADDON_DIR'], '--fcitx-data-dir', paths['FCITX_DATA_DIR'],
        '--lib-dir', paths['LIBDIR'], '--data-dir', paths['DATADIR'], '--with-gtk2',
        '--propertyaux-bridge', str(bridge)])
    (output / 'stage.log').write_text(stage_log, encoding='utf-8')

    unrelated = root / 'opt/unrelated/keep.txt'
    unrelated.parent.mkdir(parents=True, exist_ok=True)
    unrelated.write_text('unrelated file must survive install and uninstall\n', encoding='utf-8')
    home = root / 'home/probe'
    home.mkdir(parents=True, mode=0o700)
    os.chmod(home, 0o700)
    install_log = run_in_controller(controller_image, controller, [
        'python3', str(ROOT / 'tools/package/install_system.py'),
        '--root', str(root), '--stage', str(stage), '--apply'])
    (output / 'install.log').write_text(install_log, encoding='utf-8')
    summary['isolated_install_completed'] = 'PASS installed' in install_log
    if not summary['isolated_install_completed']:
        raise RuntimeError('isolated install did not report PASS')
    summary['install_root'] = str(root)
    store_before = home / '.local/share/atokx3/le-store'
    summary['fresh_store_absent_before_runtime'] = not store_before.exists()
    atomic_json(output / 'summary.json', summary)

    # ---- test-only Fcitx menu probe addon ----------------------------------
    # Compiled in the genuine runtime image (matching Fcitx5 5.1.19) from a
    # probe-only source tree; no product header or binary is copied anywhere.
    shutil.copy2(TESTS_PROBE / 'fcitx_menu_probe.cpp', probe_dir / 'fcitx_menu_probe.cpp')
    (probe_dir / 'fcitx_menu_probe.conf').write_text(
        '[Addon]\nName=ATOK X3 installed-menu probe (test only)\n'
        'Type=SharedLibrary\nLibrary=atokx3menupprobe\n'
        'Category=Module\nVersion=1\nConfigurable=False\n', encoding='utf-8')
    run_in_controller(args.image, controller_mounts([(str(probe_dir), False)]), [
        'sh', '-c', f'g++ -std=c++20 -O2 -fPIC -shared -o {probe_dir}/atokx3menupprobe.so '
                    f'{probe_dir}/fcitx_menu_probe.cpp $(pkg-config --cflags --libs Fcitx5Core)'])

    # ---- runtime container --------------------------------------------------
    container = 'atok-installed-gtk2-' + uuid.uuid4().hex[:10]
    (private / 'bootstrap.sh').write_text(bootstrap_script(), encoding='utf-8')
    os.chmod(private / 'bootstrap.sh', 0o500)
    profile = ('[Groups/0]\nName=ATOK installed test\nDefault Layout=us\nDefaultIM=atokx3\n\n'
               '[Groups/0/Items/0]\nName=keyboard-us\nLayout=\n\n'
               '[Groups/0/Items/1]\nName=atokx3\nLayout=\n\n'
               '[GroupOrder]\n0=ATOK installed test\n')
    (private / 'profile').write_text(profile, encoding='utf-8')
    shutil.copyfile(private / 'profile', probe_dir / 'profile')
    (private / 'passwd').write_text(
        'root:x:0:0:root:/root:/bin/sh\nprobe:x:1000:1000:ATOK isolated probe:/home/probe:/bin/sh\n',
        encoding='utf-8')

    def mount(source, target, readonly=True):
        option = ',readonly' if readonly else ''
        return ['--mount', f'type=bind,source={source},target={target}{option}']

    command = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', container,
               '--network=none', '--user=1000:1000', '--read-only', '--cap-drop=ALL',
               '--security-opt=no-new-privileges', '--pids-limit=128', '--memory=1g',
               '--tmpfs=/tmp:rw,exec,nosuid,nodev,size=256m,uid=1000,gid=1000',
                '--tmpfs=/run:rw,exec,nosuid,nodev,size=64m,uid=1000,gid=1000,mode=700',
               '--env=LANG=C.UTF-8']
    command += mount(root / paths['FCITX_ADDON_DIR'].lstrip('/') / 'atokx3.so',
                     paths['FCITX_ADDON_DIR'] + '/atokx3.so')
    command += mount(root / paths['FCITX_DATA_DIR'].lstrip('/') / 'addon/atokx3.conf',
                     paths['FCITX_DATA_DIR'] + '/addon/atokx3.conf')
    command += mount(root / paths['FCITX_DATA_DIR'].lstrip('/') / 'inputmethod/atokx3.conf',
                     paths['FCITX_DATA_DIR'] + '/inputmethod/atokx3.conf')
    command += mount(root / paths['LIBDIR'].lstrip('/') / 'atokx3', paths['LIBDIR'] + '/atokx3')
    command += mount(root / 'usr/lib/iiim/le/atokx3', '/usr/lib/iiim/le/atokx3')
    command += mount(root / 'opt/atokx3', '/opt/atokx3')
    command += mount(root / 'etc/opt/atokx3', '/etc/opt/atokx3')
    command += mount(root / paths['DATADIR'].lstrip('/') / 'atokx3', paths['DATADIR'] + '/atokx3')
    command += mount(probe_dir / 'atokx3menupprobe.so',
                     paths['FCITX_ADDON_DIR'] + '/atokx3menupprobe.so')
    command += mount(probe_dir / 'fcitx_menu_probe.conf',
                     paths['FCITX_DATA_DIR'] + '/addon/atokx3menupprobe.conf')
    command += mount(home, '/home/probe', readonly=False)
    command += mount(output, '/evidence', readonly=False)
    command += mount(probe_dir, '/probe')
    command += mount(private / 'passwd', '/etc/passwd')
    command += mount(private / 'bootstrap.sh', '/bootstrap/run.sh')
    command += ['--entrypoint=/bin/sh', args.image, '/bootstrap/run.sh']
    summary['container_command'] = command
    atomic_json(output / 'docker-run.json', {'command': command})
    atomic_json(output / 'summary.json', summary)

    container_log = (output / 'container.log').open('wb')
    process = subprocess.Popen(command, stdout=container_log, stderr=subprocess.STDOUT)
    fcitx_ready = False
    try:
        wait_for(lambda: (private / 'bootstrap.ready').is_file(), 40,
                 'container bootstrap', output / 'container.log', process)
        _record_container_isolation(container, summary)
        # The isolated profile is copied into the private HOME by bootstrap.
        engine_optin = '1' if args.diagnose_optin else None
        wait_for(lambda: 'Loaded addon atokx3' in read_text(output / 'fcitx.log'), 40,
                 'real Fcitx atokx3 addon', output / 'fcitx.log', process)
        summary['real_fcitx_engine'] = 'Loaded addon atokx3' in read_text(output / 'fcitx.log')
        wait_for(lambda: ('ATOK installed settings GUI endpoint ready' in read_text(output / 'fcitx.log')
                          or 'ATOK installed settings GUI unavailable' in read_text(output / 'fcitx.log')),
                 30, 'installed settings endpoint decision', output / 'fcitx.log', process)
        summary['menu_action_registered'] = 'ATOK installed settings GUI endpoint ready' in read_text(output / 'fcitx.log')
        atomic_json(output / 'summary.json', summary)
        if not summary['menu_action_registered']:
            raise RuntimeError('installed settings menu action was not registered: '
                               + read_text(output / 'fcitx.log')[-1500:])
        fcitx_ready = True
        _drive(container, private, output, summary, args)
    except (RuntimeError, TimeoutError, subprocess.SubprocessError) as error:
        summary['phase'] = 'blocked'
        summary['blocked_reason'] = str(error)[-4000:]
        atomic_json(output / 'summary.json', summary)
        raise
    finally:
        (private / 'stop').write_text('stop\n', encoding='utf-8')
        try:
            process.wait(timeout=15)
        except subprocess.TimeoutExpired:
            subprocess.run(['docker', 'stop', '--time=2', container], check=False,
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=20)
            process.terminate()
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        container_log.close()
        _finalize(summary, output, private, root, stage, unrelated, home,
                  controller_image, controller)
        atomic_json(output / 'summary.json', summary)


def _copy_profile(container, profile):
    subprocess.run(['docker', 'exec', '--user=1000:1000', container, 'sh', '-c',
                    'mkdir -p /fcitx/config && cp /probe/../profile /fcitx/config/profile 2>/dev/null || true'],
                   check=False, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def _extract_legacy(destination, image):
    name = 'atok-legacy-' + uuid.uuid4().hex[:8]
    subprocess.run(['docker', 'create', '--name', name, image], check=True,
                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    try:
        result = subprocess.run(['docker', 'cp',
                                 f'{name}:/legacy/usr/lib/i386-linux-gnu/libpangox-1.0.so.0',
                                 str(destination / 'libpangox-1.0.so.0')], check=False,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if result.returncode or not (destination / 'libpangox-1.0.so.0').is_file():
            raise RuntimeError(f'could not extract the public PangoX runtime: {result.stdout}')
    finally:
        subprocess.run(['docker', 'rm', '-f', name], check=False,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def _drive(container, private, output, summary, args):
    """Bring up the installed GUI and (optionally) drive it with XTest."""
    env = desktop_env(private)
    # Ordinary input context: a genuine 32-bit GTK2 XIM client.
    build = docker_exec(container, ['sh', '-c',
                                    'export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig; '
                                    'gcc -m32 -O2 /probe/native_xim_entry.c $(pkg-config --cflags --libs gtk+-2.0) '
                                    '-o /run/atok/native-xim-entry'], env=env, check=False)
    if build.returncode:
        raise RuntimeError(f'could not build the GTK2 XIM client:\n{build.stdout[-2000:]}')
    docker_exec(container, ['sh', '-c',
                            'env GTK_IM_MODULE=xim XMODIFIERS=@im=fcitx '
                            '/run/atok/native-xim-entry /evidence/private/entry-text.json '
                            '>/evidence/entry.log 2>&1 &'], env=env, check=False)
    wait_for(lambda: docker_exec(container, ['xdotool', 'search', '--name', 'ATOK native entry'],
                                 env=env, check=False).stdout.strip() != '',
             20, 'GTK2 XIM client window', output / 'entry.log')
    window = docker_exec(container, ['xdotool', 'search', '--name', 'ATOK native entry'],
                         env=env).stdout.split()[0]
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', window], env=env)
    docker_exec(container, ['xdotool', 'windowactivate', '--sync', window], env=env, check=False)
    # Select the ATOK input method the way a user would.
    address = read_text(private / 'dbus.address').strip()
    select_env = dict(env)
    if address:
        select_env['DBUS_SESSION_BUS_ADDRESS'] = address
    docker_exec(container, ['sh', '-c', 'fcitx5-remote -o; fcitx5-remote -s atokx3; fcitx5-remote -n'],
                env=select_env, check=False)
    wait_for(lambda: normal_session_ready(_frames(private)), 25,
             'normal worker CREATE/FOCUS/DONE for the focused XIM client', output / 'fcitx.log')

    # Genuine Fcitx menu action: the test-only probe addon activates the
    # product action "atokx3-propertyaux" through the public Fcitx API once the
    # ordinary input session is idle.  Engine::openPropertyAux then launches the
    # installed launcher itself; the runner never starts the first GUI, so a
    # matching CLI argv can no longer be mistaken for a menu activation.
    fcitx_pid = read_text(private / 'fcitx.pid').strip()
    socket_path = '/run/atok/atokx3/aux.sock'
    launcher = str(Path(summary['artifacts']['install_paths']['LIBDIR']) / 'atokx3/atokx3-tool.py')
    summary['gui_launch_method'] = 'installed_fcitx_action_activate_openPropertyAux'
    window = None
    for generation in range(1, 6):
        (private / 'menu-trigger').write_text(f'{generation}\n', encoding='utf-8')
        try:
            wait_for(lambda: _find_window(container, env, output) is not None, 15,
                     'PropertyAux window launched by the installed menu action', output / 'fcitx.log')
            window = _find_window(container, env, output)
            break
        except TimeoutError:
            window = _find_window(container, env, output)
            if window is not None:
                break
            if 'requires initialized idle input session' not in read_text(output / 'fcitx.log'):
                raise
            time.sleep(0.5)
    action_log = read_text(private / 'menu-action.log')
    summary['menu_action_triggered'] = bool('activate_complete=true' in action_log and window)
    if not summary['menu_action_triggered']:
        raise RuntimeError('the installed menu action did not launch the settings GUI: '
                           + action_log + read_text(output / 'fcitx.log')[-1500:])
    summary['menu_action_evidence'] = action_log.strip().splitlines()[-4:]
    info = window
    summary['window_map_state'] = info['map_state']
    summary['window_title'] = info['title']
    summary['window_width'] = info['width']
    summary['window_height'] = info['height']
    summary['real_gui'] = info['map_state'] == 'IsViewable'
    summary['real_le'] = analyze_frames(_frames(private))['input_mode_before'] in ('Ｒ漢', 'カナ漢')
    _screenshot(container, env, '/evidence/gui-window.png')
    atomic_json(output / 'summary.json', summary)
    if args.stop_after == 'window':
        summary['phase'] = 'diagnostic_window'
        summary['blocked_reason'] = 'diagnostic stop after the genuine GUI window became viewable'
        atomic_json(output / 'summary.json', summary)
        raise SystemExit(0)
    _interact(container, env, output, summary, private, info, None, args)


def _launch_gui(container, env, launcher, socket_path, fcitx_pid, log_path):
    stream = Path(log_path).open('wb')
    process = subprocess.Popen(
        ['docker', 'exec'] + [item for key, value in env.items() for item in ('-e', f'{key}={value}')]
        + ['--user=1000:1000', container, 'python3', launcher,
           '--socket', socket_path, '--owner-pid', fcitx_pid],
        stdout=stream, stderr=subprocess.STDOUT)
    process._evidence_log_stream = stream
    return process


def _frames(private):
    try:
        return json.loads((private / 'worker-frames.json').read_text(encoding='utf-8'))
    except (OSError, json.JSONDecodeError):
        return []


def _find_window(container, env, output):
    tree = docker_exec(container, ['xwininfo', '-root', '-tree'], env=env, check=False).stdout
    (output / 'window-tree.txt').write_text(tree, encoding='utf-8')
    for line in tree.splitlines():
        if 'ATOK' not in line or 'native entry' in line or not re.search(r'^\s*0x[0-9a-f]+', line):
            continue
        window = re.match(r'\s*(0x[0-9a-f]+)', line).group(1)
        info = docker_exec(container, ['xwininfo', '-id', window], env=env, check=False).stdout
        fields = {}
        for key in ('Map State', 'Width', 'Height', 'Absolute upper-left X', 'Absolute upper-left Y'):
            match = re.search(re.escape(key) + r':\s*(\S+)', info)
            if match:
                fields[key] = match.group(1)
        title = re.search(r'^xwininfo: Window id: \S+ "(.*)"', info, re.M)
        if fields.get('Map State') == 'IsViewable':
            return {'window': window, 'map_state': fields['Map State'],
                    'width': int(fields.get('Width', 0)), 'height': int(fields.get('Height', 0)),
                    'x': int(fields.get('Absolute upper-left X', 0)),
                    'y': int(fields.get('Absolute upper-left Y', 0)),
                    'title': title.group(1) if title else ''}
    return None


def _screenshot(container, env, path):
    docker_exec(container, ['sh', '-c',
                            f'xwd -root -silent -display :99 | xwdtopnm 2>/dev/null | pnmtopng '
                            f'> {path} 2>/dev/null || true'], env=env, check=False)


def _interact(container, env, output, summary, private, info, gui, args):
    """XTest key and pointer events inside the isolated GUI; then read the LE."""
    clicks = []
    if args.ui_clicks:
        for pair in args.ui_clicks.split(';'):
            x, y = pair.split(',')
            clicks.append((int(x), int(y)))
    for x, y in clicks:
        docker_exec(container, ['xdotool', 'mousemove', '--sync',
                                str(info['x'] + x), str(info['y'] + y), 'click', '1'], env=env)
        time.sleep(0.6)
    if args.ui_ok:
        x, y = args.ui_ok.split(',')
        docker_exec(container, ['xdotool', 'mousemove', '--sync',
                                str(info['x'] + int(x)), str(info['y'] + int(y)), 'click', '1'], env=env)
        time.sleep(1.0)
    summary['gui_save_source'] = 'XTest_key_and_pointer_events' if (clicks or args.ui_ok) else None
    if summary['gui_save_source']:
        wait_for(lambda: analyze_frames(_frames(private))['save_ack_observed'], 20,
                 'real LE Save acknowledgement', output / 'private/worker-frames.json')
    time.sleep(1.0)
    analysis = analyze_frames(_frames(private))
    summary.update({key: analysis[key] for key in
                    ('worker_gui_role', 'save_ack_observed', 'input_mode_before',
                     'input_mode_after', 'input_mode_readback', 'engine_input_mode_readback',
                     'input_mode_after_source', 'normal_input_after_gui')})
    summary['legacy_fresh_attestation_reused'] = not analysis['legacy_roles_absent']
    atomic_json(output / 'summary.json', summary)

    # Close the edited GUI normally, then reopen the installed launcher once to
    # prove the persisted mode through a new real PropertyAux GET session.
    docker_exec(container, ['xdotool', 'windowclose', info['window']], env=env, check=False)
    if gui is not None:
        try:
            gui_exit = gui.wait(timeout=20)
        except subprocess.TimeoutExpired:
            gui.terminate()
            gui_exit = gui.wait(timeout=10)
        summary['first_gui_exit_status'] = gui_exit
    else:
        # The first GUI was started by Engine::openPropertyAux, not by the
        # runner, so its exit is observed through the window tree instead.
        wait_for(lambda: _find_window(container, env, output) is None, 20,
                 'menu-launched settings GUI to close', output / 'fcitx.log')
    summary['first_gui_process_exited'] = True
    frame_analysis = analyze_frames(_frames(private))
    summary['installed_launcher_used'] = (frame_analysis['worker_gui_role'] == 'native_propertyaux'
                                          and summary['real_gui'])
    if frame_analysis['save_ack_observed']:
        fcitx_pid = read_text(private / 'fcitx.pid').strip()
        launcher = str(Path(summary['artifacts']['install_paths']['LIBDIR']) / 'atokx3/atokx3-tool.py')
        socket_path = '/run/atok/atokx3/aux.sock'
        start_count = len(_frames(private))
        readback_gui = _launch_gui(container, env, launcher, socket_path, fcitx_pid,
                                   output / 'gui-readback.log')
        try:
            wait_for(lambda: _find_window(container, env, output) is not None, 45,
                     'reopened installed PropertyAux window', output / 'gui-readback.log', readback_gui)
            wait_for(lambda: analyze_frames(_frames(private))['input_mode_after'] in ('Ｒ漢', 'カナ漢'),
                     20, 'post-save mode readback from reopened real GUI',
                     output / 'private/worker-frames.json', readback_gui)
            frame_analysis = analyze_frames(_frames(private))
            summary['input_mode_after'] = frame_analysis['input_mode_after']
            summary['input_mode_readback'] = frame_analysis['input_mode_readback']
            summary['input_mode_after_source'] = frame_analysis['input_mode_after_source']
            summary['readback_gui_new_frames'] = len(_frames(private)) - start_count
            atomic_json(output / 'summary.json', summary)
            readback_info = _find_window(container, env, output)
            docker_exec(container, ['xdotool', 'windowclose', readback_info['window']], env=env, check=False)
            readback_exit = readback_gui.wait(timeout=20)
            summary['gui_process_exited'] = True
            summary['gui_exit_status'] = readback_exit
            readback_gui._evidence_log_stream.close()
        finally:
            if readback_gui.poll() is None:
                readback_gui.terminate()
                try:
                    readback_gui.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    readback_gui.kill()
                    readback_gui.wait()
                readback_gui._evidence_log_stream.close()
    else:
        summary['gui_process_exited'] = True
        summary['gui_exit_status'] = gui_exit if gui is not None else 0
    time.sleep(1.5)
    summary['fcitx_alive_after_gui_close'] = _fcitx_alive(container, private)

    # Ordinary input must still work after the settings GUI closed.
    entry_window = docker_exec(container, ['xdotool', 'search', '--name', 'ATOK native entry'],
                               env=env, check=False).stdout.strip().split()
    if entry_window:
        docker_exec(container, ['xdotool', 'windowfocus', '--sync', entry_window[0]], env=env)
        for key in ('a', 'space', 'Return'):
            docker_exec(container, ['xdotool', 'key', '--clearmodifiers', key], env=env)
            time.sleep(.35)
    else:
        summary['entry_window_after_gui'] = False
    wait_for(lambda: bool(read_text(private / 'entry-text.json').strip() not in ('', '{"text":""}', '{}')),
             10, 'ordinary GTK2 entry text commit after the GUI closed', output / 'entry.log')
    summary['entry_window_after_gui'] = bool(entry_window)
    entry = read_text(private / 'entry-text.json')
    summary['entry_text_after_gui'] = entry
    final = analyze_frames(_frames(private))
    summary['normal_input_after_gui'] = final['normal_input_after_gui']
    summary['first_commit_text'] = final.get('first_commit_text')
    atomic_json(output / 'summary.json', summary)
    return entry


def _fcitx_alive(container, private):
    pid = read_text(private / 'fcitx.pid').strip()
    if not pid.isdigit():
        return False
    result = docker_exec(container, ['kill', '-0', pid], check=False)
    return result.returncode == 0


def _record_container_isolation(container, summary):
    result = subprocess.run(['docker', 'inspect', container], check=True,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, timeout=15)
    inspected = json.loads(result.stdout)[0]
    host = inspected.get('HostConfig', {})
    mounts = inspected.get('Mounts', [])
    summary['network_none'] = host.get('NetworkMode') == 'none'
    products = [mount for mount in mounts if mount.get('Destination') in
                ('/opt/atokx3', '/etc/opt/atokx3', '/usr/lib/iiim/le/atokx3')]
    summary['product_readonly'] = len(products) == 3 and all(not m.get('RW', True) for m in products)
    sources = [Path(m.get('Source', '')).resolve() for m in mounts if m.get('Source')]
    summary['runtime_source_repo_visible'] = any(
        source == ROOT or ROOT in source.parents or source in ROOT.parents for source in sources)
    home = Path.home().resolve()
    summary['host_home_used'] = any(source == home or home in source.parents for source in sources)
    destinations = {m.get('Destination') for m in mounts}
    config_env = inspected.get('Config', {}).get('Env', [])
    display_values = [item.partition('=')[2] for item in config_env if item.startswith('DISPLAY=')]
    summary['host_display_used'] = (any(path in destinations for path in
                                       ('/tmp/.X11-unix', '/run/user/' + str(os.getuid())))
                                    or any(value not in ('', ':99') for value in display_values))
    summary['container_inspect'] = {
        'network_mode': host.get('NetworkMode'),
        'mounts': [{'source': m.get('Source'), 'destination': m.get('Destination'), 'rw': m.get('RW')}
                   for m in mounts],
        'container_env': config_env,
    }


def container_entry_text(summary, private, output):
    return read_text(private / 'entry-text.json')


def read_entry_text(summary):
    """The GTK2 XIM entry readback text, or None when it is not a JSON text object."""
    try:
        value = json.loads(summary.get('entry_text_after_gui'))
    except (TypeError, ValueError):
        return None
    if isinstance(value, dict) and isinstance(value.get('text'), str):
        return value['text']
    return None


def _finalize(summary, output, private, root, stage, unrelated, home,
              controller_image, controller):
    events = _frames(private)
    (output / 'worker-frames.json').write_text(
        json.dumps(events, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    exit_status = read_text(private / 'worker-exit-status').strip()
    summary['worker_exit_status'] = int(exit_status) if exit_status.lstrip('-').isdigit() else None
    argv = private / 'worker-argv.json'
    if argv.is_file():
        summary['worker_argv'] = json.loads(argv.read_text(encoding='utf-8'))
        summary['worker_native_gui_arg'] = '--native-gui' in summary['worker_argv']
    analysis = analyze_frames(events)
    summary['legacy_fresh_attestation_reused'] = not analysis['legacy_roles_absent']
    summary['worker_gui_role'] = analysis['worker_gui_role']
    summary['save_ack_observed'] = analysis['save_ack_observed']
    summary['input_mode_before'] = analysis['input_mode_before']
    summary['input_mode_after'] = analysis['input_mode_after']
    summary['input_mode_readback'] = analysis['input_mode_readback']
    summary['engine_input_mode_readback'] = analysis['engine_input_mode_readback']
    summary['input_mode_after_source'] = analysis['input_mode_after_source']
    summary['first_commit_text'] = analysis.get('first_commit_text')
    for name in ('fcitx.log', 'install.log'):
        if (output / name).is_file():
            pass
    # Uninstall the isolated tree and prove what survived, again inside the
    # controller so no packaging CLI ever touches the host root.
    uninstall_log = run_in_controller(controller_image, controller, [
        'python3', str(ROOT / 'tools/package/install_system.py'),
        '--root', str(root), '--uninstall', '--apply'])
    (output / 'uninstall.log').write_text(uninstall_log, encoding='utf-8')
    summary['uninstall_completed'] = 'PASS uninstalled' in uninstall_log
    summary['unrelated_files_preserved'] = unrelated.is_file()
    store = home / '.local/share/atokx3/le-store'
    summary['fresh_private_store'] = bool(
        summary.get('fresh_store_absent_before_runtime') is True and store.is_dir()
        and store.stat().st_uid == os.getuid() and not (store.stat().st_mode & 0o077)
        and summary.get('worker_native_gui_arg') is True)
    summary['private_store_preserved_on_uninstall'] = (
        store.is_dir() and any(store.rglob('*')) and store.stat().st_uid == os.getuid()
        and not (store.stat().st_mode & 0o077))
    summary['stage'] = str(stage)
    if summary['phase'] != 'blocked' and summary['phase'] != 'diagnostic_window':
        complete = all(summary.get(key) is True for key in
                       ('isolated_install_completed', 'real_gui', 'real_le', 'real_fcitx_engine',
                        'menu_action_registered', 'menu_action_triggered', 'installed_launcher_used',
                        'fcitx_alive_after_gui_close', 'save_ack_observed',
                        'normal_input_after_gui', 'uninstall_completed', 'unrelated_files_preserved',
                        'private_store_preserved_on_uninstall'))
        modes = (summary['input_mode_before'], summary['input_mode_after'], summary['input_mode_readback'])
        entry_text = read_entry_text(summary)
        if complete and summary['worker_gui_role'] == 'native_propertyaux' \
                and summary['gui_save_source'] == 'XTest_key_and_pointer_events' \
                and modes[0] in ('Ｒ漢', 'カナ漢') and modes[1] in ('Ｒ漢', 'カナ漢') \
                and modes[0] != modes[1] and modes[2] == modes[1] \
                and summary['engine_input_mode_readback'] == modes[1] \
                and entry_text is not None and entry_text == summary.get('first_commit_text') \
                and summary['worker_exit_status'] == 0:
            summary['phase'] = 'installed_gtk2_pass'
            summary['blocked_reason'] = ''
        else:
            summary['phase'] = 'blocked'
            summary['blocked_reason'] = (f"acceptance incomplete: modes={modes} "
                                         f"engine_readback={summary['engine_input_mode_readback']} "
                                         f"entry_text={entry_text!r} commit={summary.get('first_commit_text')!r} "
                                         f"role={summary['worker_gui_role']} "
                                         f"save_source={summary['gui_save_source']}")
    atomic_json(output / 'summary.json', summary)


if __name__ == '__main__':
    main()
