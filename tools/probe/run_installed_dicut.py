#!/usr/bin/env python3
"""Installed DicUT dictionary acceptance on a private container X server only.

The genuine ATOK X3 product tree is staged and installed into an isolated root
below ``/tmp/opencode`` by the packaging CLI running inside a hardened,
network-less controller container.  That root is then mounted read-only into a
fresh runtime container together with the genuine 32-bit DicUT bridge and the
installed native worker, and the dictionary utility is driven end to end:

  isolated install -> real Fcitx Engine (installed settings endpoint, no
  hand-set opt-in) -> genuine Fcitx menu action "atokx3-dicut" -> installed
  standalone launcher ``--tool dicut`` -> genuine 32-bit DicUTAux through the
  byte-transparent native-worker proxy -> explicit native DicUT worker role
  (wire 16) -> genuine XTest key input in the genuine GUI cross-checked against
  a passive GTK_MODULES widget readback -> real-LE register/list -> conversion
  of the registered word -> GUI close with a *real* launcher/product exit
  status and Fcitx still alive -> ordinary input-context destroy, >10s idle,
  recreate -> controlled Fcitx restart on the SAME private store with the old
  worker observed EXIT 0, a genuinely new worker PID/generation, and a fresh
  real-LE listing from the new worker -> uninstall that preserves the store.

Every summary boolean is derived from an observed log line, a real process exit
status, or a recorded protocol frame.  Nothing is written from a constant, and
a partial/bootstrap run can never be marked as a pass.

Host Python only orchestrates the controller CLI and inspects evidence; it
never runs the packaging CLI or the product GUI against the host root, display,
home, or session bus.

Test-only instrumentation (never shipped, never in the source repo of the
product) lives in ``tests/probe`` and is copied into the read-only ``/probe``
mount: the GTK2 ``GTK_MODULES`` passive observer and the ``ATOKX3_GUI_LAUNCHER``
wrapper.  The installed launcher fixes ``LD_PRELOAD`` to its own shim, so the
observer is loaded through ``GTK_MODULES`` instead; the wrapper waits for the
exact installed launcher invocation so a real product exit status is recorded
without the Engine reaping it.
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import uuid

ROOT = Path(__file__).resolve().parents[2]
PROBE = ROOT / 'tools/probe'
TESTS_PROBE = ROOT / 'tests/probe'
# The installer only permits an alternate install root below /tmp/opencode, so
# the runner's scratch root is restricted to the same boundary: the default
# root or a private child of it.  Anywhere else can only fail later when
# stage/install runs, so it is rejected up front instead.
SCRATCH_ROOT_BASE = Path('/tmp/opencode')
sys.path.insert(0, str(PROBE))
sys.path.insert(0, str(TESTS_PROBE))
from external_paths import assets  # noqa: E402

# Wire message types shared with src/fcitx5/protocol.h.
WIRE_CREATE = 1
WIRE_FOCUS = 2
WIRE_KEY = 3
WIRE_DESTROY = 5
WIRE_STOP = 7
WIRE_AUX_GET = 8
WIRE_AUX_SAVE = 9
WIRE_CREATE_GUI = 10
WIRE_NATIVE_AUX_SAVE = 11
WIRE_CREATE_DICUT = 12
WIRE_DICUT_INITIAL = 13
WIRE_DICUT_SET = 14
WIRE_CREATE_NATIVE_GUI = 15
WIRE_CREATE_NATIVE_DICUT = 16
WIRE_COMMIT = 102
WIRE_DONE = 105
WIRE_AUX_REPLY = 106

ACTION_NAME = 'atokx3-dicut'
DICUT_WINDOW_TITLE = 'ATOK 辞書ユーティリティ'
ENTRY_WINDOW_TITLE = 'ATOK native entry'
# The settings GUI is opened through its *own* registered product action so the
# close/metadata probe can prove the shared GUI lock is free again.
SECOND_ENTRY_WINDOW_TITLE = 'ATOK second entry'
PROPERTYAUX_WINDOW_TITLE = 'ATOK プロパティ'
# ``close_method`` selects how the genuine DicUT toplevel is asked to finish:
# ``windowclose`` keeps the historical xdotool client-message close, ``titlebar``
# performs a real XTest pointer click on the window-manager decoration's close
# button (openbox on the private Xvfb) and ``exit-button`` performs a real XTest
# pointer click on the product's own bottom 終了 control (which hides the window
# directly and then sends its index-5 AUX Close SET).  The observed value is what
# the acceptance checker asserts.
CLOSE_METHODS = {
    'windowclose': 'xdotool_windowclose',
    'titlebar': 'wm_titlebar_button',
    'exit-button': 'dicuit_exit_button',
}
# Shared GUI lock the installed launcher takes for *both* tools.  The path is
# the parent of the private AuxService endpoint (``/run/atok/atokx3``).
GUI_LOCK_PATH = '/run/atok/atokx3/installed-gui.lock'
# Close/metadata acceptance fields required by
# ``tests/probe/check_installed_dicut_close.py`` only when
# ``--verify-settings-after-close`` is requested.
CLOSE_CHECKER_BOOL_TRUE = (
    'propertyaux_after_dicut_started', 'propertyaux_after_dicut_closed',
    'gui_lock_reacquired_after_dicut', 'original_client_after_settings',
    'second_client_after_settings',
)
CLOSE_CHECKER_BOOL_FALSE = ('gui_product_lingering_after_close',)
CLOSE_CHECKER_SCALARS = ('close_method', 'propertyaux_exit_status')
# Test-only GTK2 module loaded through GTK_MODULES by the genuine 32-bit GUI.
GTK_OBSERVER = 'atokx3dicutobserver'
GTK_OBSERVER_SO = f'lib{GTK_OBSERVER}.so'
GTK_OBSERVER_PATH = '/probe/gtkmods/gtk-2.0/2.10.0'
GUI_READBACK = '/evidence/private/gui-readback.json'
GUI_LAUNCHER_WRAPPER = '/probe/dicut-gui-launcher.py'
# A short, always-convertible romaji sample typed with real XTest events into
# the genuine GUI field *before* any registration fixture text is entered.  It
# must never be the registered target word: this only proves the GUI input path.
INPUT_CHECK_ROMAJI = 'ai'
# Screenshot-derived *window-relative* XTest targets inside the genuine DicUT
# GUI (calibrated against the real installed window: client 668x602).  They only
# steer real pointer/key events; the product's own reaction (a real AuxService
# request to the real LE) is what the acceptance observes.  Override with
# ``--ui-clicks``/``ATOK_DICUT_UI_CLICKS`` when the installed window layout
# differs.
DEFAULT_DICUT_CLICKS = {
    'registration_tab': [609, 27],
    'word': [320, 176],
    'reading': [320, 205],
    'pos': [43, 362],
    'dictionary': [403, 133],
    'dictionary_listing': [438, 133],
    'execute': [556, 108],
    'listing_tab': [50, 27],
    'search': [211, 201],
    'search_button': [443, 201],
    'search_confirm': [333, 418],
    # The product's own bottom 終了 control (window-relative), calibrated from the
    # real installed client's settled startup screenshot (the control sits at the
    # bottom-right, left of ヘルプ).  Override with ``--ui-clicks`` when the layout
    # differs.  Clicking it hides the primary without a delete-event and sends the
    # index-5 AUX Close SET.
    'exit_button': [520, 577],
}
CHECKER_BOOL_TRUE = (
    'isolated_install_completed', 'real_gui', 'real_le', 'real_fcitx_engine',
    'network_none', 'product_readonly', 'fresh_private_store',
    'installed_launcher_used', 'menu_action_triggered',
    'gui_input_commit_matches_entry', 'normal_input_after_gui',
    'original_client_input_after_gui',
    'registration_ack_observed', 'real_le_list_entry_matches',
    'conversion_matches_registered_word', 'dictionary_survives_worker_restart',
    'real_le_list_after_restart_matches', 'worker_pid_changed_on_restart',
    'fcitx_alive_after_gui_close', 'uninstall_completed',
    'private_store_preserved_on_uninstall', 'input_after_context_recreate',
)
CHECKER_BOOL_FALSE = ('host_display_used', 'host_home_used',
                      'runtime_source_repo_visible', 'legacy_fresh_attestation_reused')


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


gtk2 = _load('run_installed_gtk2', PROBE / 'run_installed_gtk2.py')
registration = _load('run_dicut_registration', PROBE / 'run_dicut_registration.py')

atomic_json = gtk2.atomic_json
read_text = gtk2.read_text
wait_for = gtk2.wait_for
docker_exec = gtk2.docker_exec
desktop_env = gtk2.desktop_env
run_in_controller = gtk2.run_in_controller
controller_mounts = gtk2.controller_mounts
parse_install_paths = gtk2.parse_install_paths
record_container_isolation = gtk2._record_container_isolation

# --------------------------------------------------------------------------- #
# Container bootstrap (runs as the container main process)
# --------------------------------------------------------------------------- #


def bootstrap_script():
    """Private X server + a *controlled* Fcitx supervisor.

    Fcitx runs one session at a time inside its own session bus.  When the
    runner creates ``/evidence/private/restart-fcitx`` the supervisor shuts the
    session down normally (so the Engine closes the native worker socket and the
    real worker is observed EXIT 0) and starts a fresh session on the SAME
    private native store.  Each session logs to its own ``fcitx-<n>.log`` so
    captures never mix generations.  Fcitx is never SIGTERM/SIGKILLed to fake a
    restart.
    """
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
    ATOK_IPC_DIAG=1 ATOK_DICUT_CAPTURE_PAYLOAD=1 \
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
fcitx_session=0
while test ! -f /evidence/private/stop; do
  fcitx_session=$((fcitx_session + 1))
  rm -f /evidence/private/restart-fcitx
  printf '%s' "$fcitx_session" > /evidence/private/fcitx-generation
  # The native supervisor gives every spawn its own unpredictable 0700
  # generation directory, so a previous worker that exited on a signal and left
  # its socket behind can never block the next session.  No stale fixed path is
  # removed here and no live process is ever unlinked underneath.
  dbus-run-session -- sh -c '
    fcitx5 --replace >/evidence/fcitx-'"$fcitx_session"'.log 2>&1 &
    fcitx_pid=$!
    printf "%s" "$fcitx_pid" > /evidence/private/fcitx.pid
    printf "%s" "${DBUS_SESSION_BUS_ADDRESS:-}" > /evidence/private/dbus.address
    while test ! -f /evidence/private/stop && test ! -f /evidence/private/restart-fcitx; do sleep 0.2; done
    fcitx5-remote -e >/dev/null 2>&1 || true
    sleep 1
    kill "$fcitx_pid" 2>/dev/null || true
    wait
  ' || true
done
# The container stops when this supervisor exits.  The current Engine session's
# real native worker finishes with it and records its own true exit status, so
# give that record a bounded moment to appear before the container goes away.
last=0
if test -f /evidence/private/worker-generation; then last=$(cat /evidence/private/worker-generation); fi
if test "$last" -gt 0; then
  for i in $(seq 1 100); do
    if test -f "/evidence/private/worker-exit-status-$last"; then break; fi
    sleep 0.1
  done
fi
'''


def proxy_wrapper_script(worker_path):
    """Installed-native-worker shim used as ATOKX3_NATIVE_WORKER.

    Every worker generation gets its own evidence files so a real worker
    restart never overwrites the previous generation's frames or exit status.
    """
    return f'''#!/bin/sh
set -eu
dir=/evidence/private
n=0
test -f "$dir/worker-generation" && n=$(cat "$dir/worker-generation")
n=$((n + 1))
printf '%s' "$n" > "$dir/worker-generation"
# The Engine-provided socket argv is the native supervisor's unpredictable
# per-generation path; the proxy's upstream socket lives beside it so no fixed
# runtime-root path is created, reused or removed across generations.
real="$(dirname "$2")/worker-real.sock"
exec python3 /probe/native_worker_proxy.py \\
  --log "$dir/worker-frames-$n.json" \\
  --exit-status "$dir/worker-exit-status-$n" \\
  --argv-out "$dir/worker-argv-$n.json" \\
  --worker-stderr "$dir/worker-stderr-$n.log" \\
  --worker {worker_path} \\
  --real-socket "$real" \\
  -- "$@"
'''


# --------------------------------------------------------------------------- #
# Frame analysis
# --------------------------------------------------------------------------- #
def worker_generations(private):
    """All recorded native-worker generations, oldest first."""
    generations = []
    for path in sorted(private.glob('worker-frames-*.json'),
                       key=lambda item: int(item.stem.rsplit('-', 1)[1])):
        try:
            generations.append(json.loads(path.read_text(encoding='utf-8')))
        except (OSError, json.JSONDecodeError):
            generations.append([])
    return generations


def merged_frames(private):
    return [event for frames in worker_generations(private) for event in frames]


def fcitx_generation(private):
    text = read_text(private / 'fcitx-generation').strip()
    return int(text) if text.isdigit() else 0


def fcitx_log(output, generation):
    return output / f'fcitx-{generation}.log'


def worker_exit_status(private, generation):
    text = read_text(private / f'worker-exit-status-{generation}').strip()
    return int(text) if text.lstrip('-').isdigit() else None


def gui_launcher_records(private):
    records = []
    for path in sorted(private.glob('gui-launcher-*.json'),
                       key=lambda item: int(item.stem.rsplit('-', 1)[1])):
        try:
            records.append(json.loads(path.read_text(encoding='utf-8')))
        except (OSError, json.JSONDecodeError):
            continue
    return records


def menu_launcher_record(private):
    """The test-only wrapper record for a menu-launched DicUT GUI, if any."""
    for record in gui_launcher_records(private):
        if 'dicut' in (record.get('wrapper_argv') or []):
            return record
    return None


def product_capture(private, generation):
    """Host path of the product capture the wrapper wrote for this generation."""
    return private / f'gui-product-{generation}.log'


def gui_readback(private):
    """Focused-entry texts from the passive GTK_MODULES observer."""
    try:
        payload = json.loads(read_text(private / 'gui-readback.json'))
    except (json.JSONDecodeError, ValueError):
        return []
    entries = payload.get('entries') if isinstance(payload, dict) else None
    if not isinstance(entries, list):
        return []
    return [entry.get('text') for entry in entries if isinstance(entry, dict)]

def entry_text(private):
    try:
        payload = json.loads(read_text(private / 'entry-text.json'))
    except (json.JSONDecodeError, ValueError):
        return None
    return payload.get('text') if isinstance(payload, dict) else None


def analyze_frames(events):
    """Derive the protocol-backed summary fields from observed worker frames."""
    result = {
        'worker_gui_role': None, 'legacy_fresh_attestation_reused': False,
        'native_dicut_created': False, 'native_dicut_completed': False,
        'commits': [], 'aux_request_commands': [], 'normal_input_after_gui': False,
    }
    if not events:
        return result
    completed = {e.get('request') for e in events
                 if e.get('direction') == 'worker_to_client' and e.get('type') == WIRE_DONE}
    creates = [e for e in events if e.get('direction') == 'client_to_worker'
               and e.get('type') == WIRE_CREATE_NATIVE_DICUT]
    result['native_dicut_created'] = bool(creates)
    result['native_dicut_completed'] = bool(creates) and any(
        e.get('request') in completed for e in creates)
    if result['native_dicut_created'] and result['native_dicut_completed']:
        result['worker_gui_role'] = 'native_dicut'
    # The historical fresh DicUT role (12) is attestation-gated; the installed
    # acceptance must never fall back to it.
    result['legacy_fresh_attestation_reused'] = any(
        e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_CREATE_DICUT
        for e in events)
    result['commits'] = [e.get('text') for e in events
                         if e.get('direction') == 'worker_to_client' and e.get('type') == WIRE_COMMIT
                         and isinstance(e.get('text'), str)]
    for event in events:
        if event.get('direction') != 'client_to_worker':
            continue
        aux = event.get('aux') if isinstance(event.get('aux'), dict) else None
        ints = (aux or {}).get('ints') or []
        if event.get('type') in (WIRE_AUX_GET, WIRE_NATIVE_AUX_SAVE, WIRE_DICUT_INITIAL, WIRE_DICUT_SET) \
                and len(ints) >= 3:
            result['aux_request_commands'].append(ints[2])
    return result


def normal_session_ready(events):
    completed = {e.get('request') for e in events
                 if e.get('direction') == 'worker_to_client' and e.get('type') == WIRE_DONE}
    created = {e.get('session') for e in events
               if e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_CREATE
               and e.get('request') in completed}
    focused = {e.get('session') for e in events
               if e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_FOCUS
               and e.get('request') in completed}
    return bool(created & focused)


def normal_sessions(events):
    """Sessions of acknowledged ordinary XIM frontends, in creation order."""
    completed = {e.get('request') for e in events
                 if e.get('direction') == 'worker_to_client' and e.get('type') == WIRE_DONE}
    return [e.get('session') for e in events
            if e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_CREATE
            and e.get('request') in completed]


def latest_session_ready(private):
    """Completed ordinary CREATE+FOCUS inside the newest worker generation.

    ``merged_frames`` accumulates every generation, so a restart check must look
    only at the frames the *new* worker recorded.
    """
    generations = worker_generations(private)
    if not generations:
        return False
    return normal_session_ready(generations[-1])


def normal_input_after_gui(events, session, gui_index):
    """A real ordinary-session KEY committed after the genuine DicUT session."""
    if session is None or gui_index is None or gui_index < 0:
        return False
    keys = [index for index, event in enumerate(events)
            if index > gui_index and event.get('direction') == 'client_to_worker'
            and event.get('type') == WIRE_KEY and event.get('session') == session]
    commits = [index for index, event in enumerate(events)
               if event.get('direction') == 'worker_to_client'
               and event.get('type') == WIRE_COMMIT and event.get('session') == session]
    return any(commit > key for key in keys for commit in commits)


def focus_after(events, index):
    """A real FOCUS on an ordinary client observed after ``index``."""
    return any(event.get('direction') == 'client_to_worker'
               and event.get('type') == WIRE_FOCUS
               for event in events[index:])


def original_client_input_after_gui(events, session, gui_index, *, window_reused,
                                    pid_reused, alive, no_restart, mirror, expected):
    """The *same* original ordinary client received a real commit after the GUI.

    Unlike ``normal_input_after_gui`` this can only hold when the exact original
    application process *and* window survived the genuine DicUT GUI (no close,
    no relaunch, no client/Fcitx/worker restart for this phase) and the real-LE
    commit text equals the fresh passive widget mirror of that same client.
    """
    if not (window_reused and pid_reused and alive and no_restart):
        return False
    if not expected or mirror != expected:
        return False
    return normal_input_after_gui(events, session, gui_index)


def commits_after(events, index):
    return [e.get('text') for e in events[index:]
            if e.get('direction') == 'worker_to_client' and e.get('type') == WIRE_COMMIT
            and isinstance(e.get('text'), str)]


def decode_listing_evidence(capture_path, target):
    """Real-LE single-row listing for the target, decoded from a GUI capture.

    Reuses ``run_dicut_registration.parse_capture_frames`` (the exact same
    ``DICUT_CAPTURE`` frames the registration decoder consumes) but only
    requires the *listing* reply, so the post-restart query can be judged from
    the new worker's GUI session without re-registering the target.
    """
    frames = registration.parse_capture_frames(read_text(capture_path))
    return [frame for frame in frames
            if frame['event'] == 'aux_reply' and frame['command'] == 0x05200001
            and frame['strings'] == [target['reading'], target['word']]]


# --------------------------------------------------------------------------- #
def summary_template(output):
    template = {
        'phase': 'bootstrap',
        'blocked_reason': 'installed DicUT acceptance has not started',
        'unfulfilled': [],
        'evidence_dir': str(output),
        # checker booleans (positive)
        'isolated_install_completed': False, 'real_gui': False, 'real_le': False,
        'real_fcitx_engine': False, 'network_none': None, 'product_readonly': None,
        'fresh_private_store': False, 'installed_launcher_used': False,
        'menu_action_registered': False, 'menu_action_triggered': False,
        'gui_input_commit_matches_entry': False, 'normal_input_after_gui': False,
        'original_client_input_after_gui': False,
        'registration_ack_observed': False, 'real_le_list_entry_matches': False,
        'conversion_matches_registered_word': False,
        'dictionary_survives_worker_restart': False,
        'real_le_list_after_restart_matches': False,
        'worker_pid_changed_on_restart': False,
        'fcitx_alive_after_gui_close': False, 'uninstall_completed': False,
        'private_store_preserved_on_uninstall': False,
        'input_after_context_recreate': False,
        # checker booleans (negative)
        'host_display_used': None, 'host_home_used': None,
        'runtime_source_repo_visible': None, 'legacy_fresh_attestation_reused': None,
        # checker strings / integers
        'worker_gui_role': None, 'registration_source': None,
        'gui_input_source': None, 'commit_source': None,
        'gui_exit_status': None, 'worker_exit_status': None,
        'idle_seconds_after_context_destroy': None,
        # close-method / post-DicUT settings metadata (check_installed_dicut_close)
        'close_method': None, 'propertyaux_after_dicut_started': None,
        'propertyaux_after_dicut_closed': None, 'gui_lock_reacquired_after_dicut': None,
        'original_client_after_settings': None, 'second_client_after_settings': None,
        'gui_product_lingering_after_close': None, 'propertyaux_exit_status': None,
        'second_client_window': None, 'second_client_pid': None,
        'second_client_pid_reused': None, 'second_client_window_reused': None,
        'close_diagnostic': None, 'gui_lock_probe': None,
        'propertyaux_refusal_engine_log': None, 'propertyaux_refusal_action_log': None,
        'propertyaux_refusal_launcher_log': None,
        'propertyaux_lingering_after_close': None, 'propertyaux_close_diagnostic': None,
        'propertyaux_titlebar_close_attempts': None,
        'propertyaux_titlebar_close_frame_extents': None,
        'dicuit_window_after_close': None,
        # diagnostics
        'worker_generations': 0, 'worker_argv': None, 'worker_native_dicut_arg': False,
        'window_map_state': None, 'window_title': None, 'window_geometry': None,
        'installed_launcher_argv': None, 'menu_action_evidence': None,
        'registration': None, 'gui_commits': [], 'gui_input_readback': [],
        'conversion_commits': [], 'post_restart_listing': [],
        'gui_launcher_records': [], 'gui_launcher_wrapper_argv': None,
        'gui_product_capture': None,
        'restart_old_worker_pid': None, 'restart_old_worker_generation': None,
        'restart_old_worker_exit_status': None, 'restart_new_worker_pid': None,
        'restart_new_worker_generation': None, 'restart_fcitx_generation': None,
        'post_restart_gui_exit_status': None,
        'post_restart_close_method': None,
        'post_restart_titlebar_close_attempts': None,
        'post_restart_titlebar_close_frame_extents': None,
        'post_restart_dicuit_window_after_close': None, 'entry_text_after_recreate': None,
        'entry_text_after_conversion': None,
        'original_client_window': None, 'original_client_pid': None,
        'original_client_window_after': None, 'original_client_pid_after': None,
        'original_client_window_reused': False, 'original_client_pid_reused': False,
        'original_client_alive_after_gui_close': False,
        'original_client_focus_after_gui': False,
        'original_client_no_restart': False,
        'fresh_store_absent_before_runtime': None, 'unrelated_files_preserved': False,
        'controller_image': None, 'workroot': None, 'install_root': None,
    }
    return template


def parse_clicks(arguments_value):
    clicks = {name: list(point) for name, point in DEFAULT_DICUT_CLICKS.items()}
    raw = arguments_value or os.environ.get('ATOK_DICUT_UI_CLICKS')
    if not raw:
        return clicks
    try:
        override = json.loads(raw)
    except (ValueError, TypeError) as error:
        raise SystemExit(f'invalid --ui-clicks/ATOK_DICUT_UI_CLICKS JSON: {error}')
    if not isinstance(override, dict):
        raise SystemExit('--ui-clicks/ATOK_DICUT_UI_CLICKS must be a JSON object of name->[x,y]')
    for name, point in override.items():
        if name not in clicks or not isinstance(point, (list, tuple)) or len(point) != 2:
            raise SystemExit(f'invalid DicUT click override: {name}={point!r}')
        clicks[name] = [int(point[0]), int(point[1])]
    return clicks


def validated_scratch_root(value):
    """Return a validated scratch root for this run's private workroot.

    The runner stages ~100 MB per run, so the scratch root is configurable.  It
    is, however, bounded by the installer contract: ``install_system.py`` only
    permits an alternate install root below ``/tmp/opencode``, so only the
    default root or a private child of it is supported and anything else is
    rejected up front (never accepted here and then failed during install).  The
    path must be absolute, a real (never symlinked) directory owned by this UID
    and not group/other writable.  A fresh, unpredictable ``mkdtemp`` 0700
    directory is created below it on every run, so no existing evidence is ever
    overwritten.
    """
    scratch = Path(value).expanduser()
    if not scratch.is_absolute():
        raise SystemExit(f'--scratch-root must be an absolute path: {value}')
    if scratch.is_symlink():
        raise SystemExit(f'--scratch-root must not be a symlink: {scratch}')
    resolved = scratch.resolve()
    if resolved != SCRATCH_ROOT_BASE and SCRATCH_ROOT_BASE not in resolved.parents:
        raise SystemExit(
            f'--scratch-root must be {SCRATCH_ROOT_BASE} or a private child of it '
            f'(the installer only allows alternate roots below {SCRATCH_ROOT_BASE}); '
            f'got {scratch}')
    if resolved == ROOT or ROOT in resolved.parents:
        raise SystemExit(f'--scratch-root must stay outside the repository: {scratch}')
    try:
        scratch.mkdir(parents=True, exist_ok=True, mode=0o700)
    except OSError as error:
        raise SystemExit(f'--scratch-root is not creatable: {scratch}: {error}')
    if scratch.is_symlink() or not scratch.is_dir():
        raise SystemExit(f'--scratch-root must be a real directory: {scratch}')
    resolved = scratch.resolve()
    if resolved != SCRATCH_ROOT_BASE and SCRATCH_ROOT_BASE not in resolved.parents:
        raise SystemExit(f'--scratch-root resolves outside {SCRATCH_ROOT_BASE}: {resolved}')
    info = scratch.stat()
    if info.st_uid != os.getuid():
        raise SystemExit(f'--scratch-root must be owned by UID {os.getuid()}: {scratch}')
    if info.st_mode & 0o022:
        raise SystemExit(f'--scratch-root must not be group/other writable: {scratch}')
    if not os.access(scratch, os.W_OK | os.X_OK):
        raise SystemExit(f'--scratch-root must be writable and searchable: {scratch}')
    return scratch


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--fixture', type=Path, required=True)
    parser.add_argument('--scratch-root', type=Path,
                        default=Path(os.environ.get('ATOK_DICUT_SCRATCH_ROOT', str(SCRATCH_ROOT_BASE))),
                        help=f'directory for the per-run private 0700 workroot; must be '
                             f'{SCRATCH_ROOT_BASE} or a private child of it (the installer '
                             f'only allows alternate roots below {SCRATCH_ROOT_BASE})')
    parser.add_argument('--artifacts', type=Path,
                        help='directory with fcitx5/atokx3.so, worker/atok-worker, propertyaux/*')
    parser.add_argument('--addon', type=Path)
    parser.add_argument('--worker', type=Path)
    parser.add_argument('--bridge', type=Path)
    parser.add_argument('--image', default='atok-installed-gtk2:resolute')
    parser.add_argument('--ui-clicks', help='JSON object overriding window-relative DicUT XTest points')
    parser.add_argument('--close-method', choices=tuple(CLOSE_METHODS), default='windowclose',
                        help='how the genuine DicUT toplevel is asked to finish '
                             '(windowclose=xdotool client message, titlebar=real WM decoration click)')
    parser.add_argument('--verify-settings-after-close', action='store_true',
                        help='after the DicUT close prove the shared GUI lock is free again and '
                             'the registered settings action still opens/closes with input handoff')
    parser.add_argument('--stop-after', choices=('window', 'menu', 'close'),
                        help='diagnostic: stop once the menu action / GUI window / close is observed')
    args = parser.parse_args()

    output = args.output_dir.expanduser().resolve()
    if output == ROOT or ROOT in output.parents:
        raise SystemExit('evidence must be outside the repository')
    if output.exists() and any(output.iterdir()):
        raise SystemExit(f'evidence directory must be new and empty: {output}')
    output.mkdir(parents=True, exist_ok=True, mode=0o700)
    try:
        output.chmod(0o700)
    except OSError:
        pass
    if output.is_symlink() or ROOT in output.parents:
        raise SystemExit('evidence must be a real directory outside the repository')

    fixture = args.fixture.expanduser().resolve(strict=True)
    if fixture == ROOT or ROOT in fixture.parents:
        raise SystemExit('dictionary fixture stays outside repository')
    target = json.loads(fixture.read_text(encoding='utf-8'))
    for key in ('word', 'reading', 'romaji', 'dictionary_set', 'part_of_speech'):
        if not isinstance(target.get(key), str) or not target[key]:
            raise SystemExit(f'invalid fixture field: {key}')
    if target.get('expected_segment_count') != 1:
        raise SystemExit('fixture expected_segment_count must be 1')
    clicks = parse_clicks(args.ui_clicks)

    if sys.platform != 'linux' or not hasattr(os, 'getuid') or os.getuid() != 1000:
        raise SystemExit('isolated installed GUI probe requires host UID 1000')

    summary = summary_template(output)
    summary['close_method'] = CLOSE_METHODS[args.close_method]
    summary['verify_settings_after_close'] = bool(args.verify_settings_after_close)
    summary['clicks'] = clicks
    atomic_json(output / 'summary.json', summary)

    private = output / 'private'
    probe_dir = private / 'probe'
    probe_dir.mkdir(parents=True, mode=0o700)
    private.mkdir(exist_ok=True, mode=0o700)
    try:
        private.chmod(0o700)
    except OSError:
        pass

    # ---- artifacts ---------------------------------------------------------
    base = (args.artifacts or Path(os.environ.get(
        'ATOK_INSTALLED_DICUT_ARTIFACTS', str(ROOT / 'build')))).expanduser()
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
    summary['fixture'] = {'path': str(fixture), 'word': target['word'],
                          'dictionary_set': target['dictionary_set']}
    atomic_json(output / 'summary.json', summary)

    # ---- helpers mounted read-only, never the source repository ------------
    shutil.copy2(PROBE / 'native_worker_proxy.py', probe_dir / 'native_worker_proxy.py')
    shutil.copy2(PROBE / 'native_xim_entry.c', probe_dir / 'native_xim_entry.c')
    shutil.copy2(TESTS_PROBE / 'fcitx_dicut_menu_probe.cpp', probe_dir / 'fcitx_dicut_menu_probe.cpp')
    shutil.copy2(TESTS_PROBE / 'fcitx_menu_probe.cpp', probe_dir / 'fcitx_menu_probe.cpp')
    shutil.copy2(TESTS_PROBE / 'dicut_gtk_observer.c', probe_dir / 'dicut_gtk_observer.c')
    shutil.copy2(TESTS_PROBE / 'dicut_gui_launcher.py', probe_dir / 'dicut-gui-launcher.py')
    (probe_dir / 'dicut-gui-launcher.py').chmod(0o755)
    proxy_path = str(Path(paths['LIBDIR']) / 'atokx3/atok-worker')
    (probe_dir / 'native-worker-proxy').write_text(proxy_wrapper_script(proxy_path), encoding='utf-8')
    (probe_dir / 'native-worker-proxy').chmod(0o755)
    module_dir = Path(GTK_OBSERVER_PATH[len('/probe/'):]) / 'modules'
    modules_on_host = probe_dir / module_dir
    modules_on_host.mkdir(parents=True, exist_ok=True)
    summary['gtk_observer_module'] = str(modules_on_host / GTK_OBSERVER_SO)

    # ---- stage + isolated install ------------------------------------------
    external = assets()
    for required in (external / 'root/opt/atokx3', external / 'root/etc/opt/atokx3',
                     external / 'root/usr/lib/iiim/le/atokx3/atokx3.so',
                     external / 'update/opt/atokx3/lib/server'):
        if not required.exists():
            raise SystemExit(f'external product asset missing: {required}')
    if not (external / 'root/opt/atokx3/lib/client/xaux/DicUTAux').is_file():
        raise SystemExit('external product DicUTAux asset missing')
    scratch = validated_scratch_root(args.scratch_root)
    workroot = Path(tempfile.mkdtemp(prefix='installed-dicut-', dir=str(scratch)))
    workroot.chmod(0o700)
    stage = workroot / 'stage'
    root = workroot / 'install-root'
    root.mkdir(mode=0o755)
    summary['scratch_root'] = str(scratch)
    summary['workroot'] = str(workroot)
    controller_image = os.environ.get(gtk2.CONTROLLER_IMAGE_ENV, gtk2.CONTROLLER_IMAGE_DEFAULT)
    summary['controller_image'] = controller_image
    controller = controller_mounts([(str(ROOT), True), (str(external), True),
                                    (str(addon.parent), True), (str(worker.parent), True),
                                    (str(bridge), True), (str(workroot), False)])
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
    home.chmod(0o700)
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

    # ---- test-only Fcitx DicUT menu probe addon ----------------------------
    (probe_dir / 'fcitx_dicut_menu_probe.conf').write_text(
        '[Addon]\nName=ATOK X3 installed DicUT menu probe (test only)\n'
        'Type=SharedLibrary\nLibrary=atokx3dicutmenupprobe\n'
        'Category=Module\nVersion=1\nConfigurable=False\n', encoding='utf-8')
    run_in_controller(args.image, controller_mounts([(str(probe_dir), False)]), [
        'sh', '-c', f'g++ -std=c++20 -O2 -fPIC -shared -o {probe_dir}/atokx3dicutmenupprobe.so '
                    f'{probe_dir}/fcitx_dicut_menu_probe.cpp $(pkg-config --cflags --libs Fcitx5Core)'])
    # A second test-only probe addon activates the *settings* action
    # "atokx3-propertyaux" through the same public Fcitx API, so the post-DicUT
    # lock/handoff proof goes through the registered product action and not a
    # runner-spawned launcher.
    (probe_dir / 'fcitx_menu_probe.conf').write_text(
        '[Addon]\nName=ATOK X3 installed menu probe (test only)\n'
        'Type=SharedLibrary\nLibrary=atokx3menupprobe\n'
        'Category=Module\nVersion=1\nConfigurable=False\n', encoding='utf-8')
    run_in_controller(args.image, controller_mounts([(str(probe_dir), False)]), [
        'sh', '-c', f'g++ -std=c++20 -O2 -fPIC -shared -o {probe_dir}/atokx3menupprobe.so '
                    f'{probe_dir}/fcitx_menu_probe.cpp $(pkg-config --cflags --libs Fcitx5Core)'])

    # ---- test-only passive GTK2 observer module ----------------------------
    # The installed launcher fixes LD_PRELOAD, so the observer is a real
    # GTK_MODULES module compiled against the same 32-bit GTK2 the product uses.
    run_in_controller(args.image, controller_mounts([(str(probe_dir), False)]), [
        'sh', '-c',
        'export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig; '
        f'gcc -m32 -shared -fPIC -O2 -o {modules_on_host / GTK_OBSERVER_SO} '
        f'{probe_dir / "dicut_gtk_observer.c"} $(pkg-config --cflags --libs gtk+-2.0)'])
    if not (modules_on_host / GTK_OBSERVER_SO).is_file():
        raise RuntimeError('could not build the test-only GTK2 observer module')

    # ---- runtime container --------------------------------------------------
    container = 'atok-installed-dicut-' + uuid.uuid4().hex[:10]
    (private / 'bootstrap.sh').write_text(bootstrap_script(), encoding='utf-8')
    (private / 'bootstrap.sh').chmod(0o500)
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

    real_launcher = str(Path(paths['LIBDIR']) / 'atokx3/atokx3-tool.py')
    command = ['docker', 'run', '--rm', '--init', '--pull=never', '--name', container,
               '--network=none', '--user=1000:1000', '--read-only', '--cap-drop=ALL',
               '--security-opt=no-new-privileges', '--pids-limit=128', '--memory=1g',
               '--tmpfs=/tmp:rw,exec,nosuid,nodev,size=256m,uid=1000,gid=1000',
               '--tmpfs=/run:rw,exec,nosuid,nodev,size=64m,uid=1000,gid=1000,mode=700',
               '--env=LANG=C.UTF-8', '--env=ATOK_IPC_DIAG=1',
               '--env=ATOK_DICUT_CAPTURE_PAYLOAD=1',
               '--env=ATOK_MENU_PROBE_ACTION=' + ACTION_NAME,
               '--env=ATOK_MENU_PROBE_TRIGGER=/evidence/private/dicut-menu-trigger',
               '--env=ATOK_MENU_PROBE_RECORD=/evidence/private/dicut-menu-action.log',
               # Test-only instrumentation: passive GTK2 observer + launcher
               # wrapper.  The wrapper is named by ATOKX3_GUI_LAUNCHER, which the
               # Engine honours for the installed GUI; it forwards the exact
               # installed launcher argv/env and records the real exit status.
               '--env=GTK_MODULES=' + GTK_OBSERVER,
               '--env=GTK_PATH=' + GTK_OBSERVER_PATH,
               '--env=ATOK_XIM_READBACK_JSON=' + GUI_READBACK,
               '--env=ATOKX3_GUI_LAUNCHER=' + GUI_LAUNCHER_WRAPPER,
               '--env=ATOK_INSTALLED_DICUT_LAUNCHER=' + real_launcher,
               '--env=ATOK_INSTALLED_DICUT_PYTHON=/usr/bin/python3',
               '--env=ATOK_GUI_LAUNCHER_EVIDENCE=/evidence/private']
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
    command += mount(probe_dir / 'atokx3dicutmenupprobe.so',
                     paths['FCITX_ADDON_DIR'] + '/atokx3dicutmenupprobe.so')
    command += mount(probe_dir / 'fcitx_dicut_menu_probe.conf',
                     paths['FCITX_DATA_DIR'] + '/addon/atokx3dicutmenupprobe.conf')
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
    try:
        wait_for(lambda: (private / 'bootstrap.ready').is_file(), 40,
                 'container bootstrap', output / 'container.log', process)
        record_container_isolation(container, summary)
        wait_for(lambda: 'Loaded addon atokx3' in read_text(fcitx_log(output, 1)), 40,
                 'real Fcitx atokx3 addon', fcitx_log(output, 1), process)
        summary['real_fcitx_engine'] = 'Loaded addon atokx3' in read_text(fcitx_log(output, 1))
        wait_for(lambda: 'Loaded addon atokx3dicutmenupprobe' in read_text(fcitx_log(output, 1)), 20,
                 'installed DicUT menu probe addon', fcitx_log(output, 1), process)
        wait_for(lambda: 'Loaded addon atokx3menupprobe' in read_text(fcitx_log(output, 1)), 20,
                 'installed settings menu probe addon', fcitx_log(output, 1), process)
        summary['phase'] = 'running'
        _drive(container, private, output, summary, args, target, paths, clicks)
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
        _finalize(summary, output, private, root, unrelated, home,
                  controller_image, controller)
        atomic_json(output / 'summary.json', summary)


def _find_dicut_window(container, env, output):
    tree = docker_exec(container, ['xwininfo', '-root', '-tree'], env=env, check=False).stdout
    (output / 'window-tree.txt').write_text(tree, encoding='utf-8')
    for line in tree.splitlines():
        if not re.search(r'^\s*0x[0-9a-f]+', line):
            continue
        if 'ATOK 辞書' not in line and DICUT_WINDOW_TITLE not in line:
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


def _entry_window(container, env):
    found = docker_exec(container, ['xdotool', 'search', '--name', ENTRY_WINDOW_TITLE],
                        env=env, check=False).stdout.strip().split()
    return found[0] if found else None


def _window_pid(container, env, window):
    """The _NET_WM_PID of a real client window, as reported by the X server."""
    text = docker_exec(container, ['xdotool', 'getwindowpid', window],
                       env=env, check=False).stdout.strip()
    return int(text) if text.isdigit() else None


def _pid_alive(container, env, pid):
    return docker_exec(container, ['kill', '-0', str(pid)], env=env, check=False).returncode == 0


def _find_titled_window(container, env, output, needle, only_viewable=True):
    """The top-level whose xwininfo title contains ``needle``.

    ``only_viewable`` keeps the historical behaviour (the live GUI); passing
    False also reports a client that closed/iconified itself, which is how the
    close chain is proven not to be inferred from map state alone.
    """
    tree = docker_exec(container, ['xwininfo', '-root', '-tree'], env=env, check=False).stdout
    (output / 'window-tree.txt').write_text(tree, encoding='utf-8')
    for line in tree.splitlines():
        if not re.search(r'^\s*0x[0-9a-f]+', line) or needle not in line:
            continue
        window = re.match(r'\s*(0x[0-9a-f]+)', line).group(1)
        info = docker_exec(container, ['xwininfo', '-id', window], env=env, check=False).stdout
        fields = {}
        for key in ('Map State', 'Width', 'Height', 'Absolute upper-left X', 'Absolute upper-left Y'):
            match = re.search(re.escape(key) + r':\s*(\S+)', info)
            if match:
                fields[key] = match.group(1)
        title = re.search(r'^xwininfo: Window id: \S+ "(.*)"', info, re.M)
        if only_viewable and fields.get('Map State') != 'IsViewable':
            continue
        return {'window': window, 'map_state': fields.get('Map State'),
                'width': int(fields.get('Width', 0)), 'height': int(fields.get('Height', 0)),
                'x': int(fields.get('Absolute upper-left X', 0)),
                'y': int(fields.get('Absolute upper-left Y', 0)),
                'title': title.group(1) if title else ''}
    return None


def _dicuit_window_state(container, env, output):
    """Dump the DicUT toplevel's map state/WM state after a close attempt.

    A closed (WM_DELETE_WINDOW honoured) client and an iconified/hidden client
    both leave the screen, so the raw state is preserved as evidence instead of
    being inferred from the window's absence.
    """
    found = _find_titled_window(container, env, output, DICUT_WINDOW_TITLE, only_viewable=False)
    if found is None:
        return None
    window = found['window']
    wm_state = docker_exec(container, ['xprop', '-id', window, 'WM_STATE', '_NET_WM_STATE'],
                           env=env, check=False).stdout
    pid = _window_pid(container, env, window)
    state = {'window': window, 'map_state': found['map_state'], 'pid': pid,
             'wm_properties': wm_state, 'pid_alive': bool(pid) and _pid_alive(container, env, pid)}
    (output / 'dicuit-window-after-close.txt').write_text(
        f"xwininfo: {window} map_state={found['map_state']} pid={pid}\n{wm_state}", encoding='utf-8')
    return state


def _find_propertyaux_window(container, env, output):
    return _find_titled_window(container, env, output, PROPERTYAUX_WINDOW_TITLE)


def _second_window(container, env):
    found = docker_exec(container, ['xdotool', 'search', '--name', SECOND_ENTRY_WINDOW_TITLE],
                        env=env, check=False).stdout.strip().split()
    return found[0] if found else None


def _frame_extents(container, env, window):
    """The real WM-reported frame extents (left, right, top, bottom), or None."""
    text = docker_exec(container, ['xprop', '-id', window, '_NET_FRAME_EXTENTS'],
                       env=env, check=False).stdout
    match = re.search(r'_NET_FRAME_EXTENTS\s*=\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+)', text)
    if match:
        return tuple(int(match.group(i)) for i in range(1, 5))
    return None


def _click_exit_button(container, env, output, window, clicks, *,
                       label='exit-button'):
    """A real XTest pointer click on the genuine DicUT window's own 終了 control.

    The product's Exit control hides the primary *directly* - it never raises a
    delete-event - and then dispatches its index-5 AUX Close SET; the acceptance
    observes the resulting real launcher/product exit and flock release, not a
    synthetic client message.  The target is window-relative and calibrated
    against the real installed client; override it with ``--ui-clicks`` when the
    installed layout differs.
    """
    _screenshot(container, env, output, f'{label}-before')
    attempts = []
    relative = clicks['exit_button']
    for _ in range(4):
        current = _find_titled_window(container, env, output, DICUT_WINDOW_TITLE)
        if current is None:
            break
        point = (current['x'] + relative[0], current['y'] + relative[1])
        attempts.append({'point': list(point), 'window': current['window'],
                         'geometry': [current['x'], current['y'],
                                      current['width'], current['height']]})
        docker_exec(container, ['xdotool', 'mousemove', '--sync', str(point[0]), str(point[1]),
                                'click', '1'], env=env, check=False)
        time.sleep(1.0)
    return attempts, list(relative)


def _click_titlebar_close(container, env, output, summary, window, *,
                          title=DICUT_WINDOW_TITLE,
                          attempts_key='titlebar_close_attempts',
                          extents_key='titlebar_close_frame_extents',
                          label='titlebar'):
    """A real XTest pointer click on the openbox decoration's close button.

    The genuine toplevel is reparented into a window-manager frame; its close
    control is the rightmost titlebar button.  The pointer target is derived
    from the real client geometry plus the WM-reported ``_NET_FRAME_EXTENTS``,
    and a screenshot is saved before and after.  A synthetic XDestroyWindow or
    a window-manager close message is never substituted for the pointer event.
    """
    _screenshot(container, env, output, f'{label}-before')
    attempts = []
    extents = None
    for _ in range(4):
        current = _find_titled_window(container, env, output, title)
        if current is None:
            break
        left, right, top, bottom = _frame_extents(container, env, current['window']) or (0, 4, 24, 0)
        extents = [left, right, top, bottom]
        titlebar = top if top > 0 else 22
        border = right if right > 0 else 4
        frame_right = current['x'] + current['width'] + border
        frame_top = current['y'] - titlebar
        point = (frame_right - 2 - titlebar // 2, frame_top + titlebar // 2)
        attempts.append({'point': list(point), 'window': current['window'],
                         'geometry': [current['x'], current['y'], current['width'], current['height']]})
        docker_exec(container, ['xdotool', 'mousemove', '--sync', str(point[0]), str(point[1]),
                                'click', '1'], env=env, check=False)
        time.sleep(1.0)
    summary[attempts_key] = attempts
    summary[extents_key] = extents
    _screenshot(container, env, output, f'{label}-after')


def _proc_cmdlines(container, env, needles):
    """Processes whose /proc cmdline contains any of ``needles``."""
    script = ('for p in /proc/[0-9]*; do '
              'line=$(tr "\\0" " " < "$p/cmdline" 2>/dev/null); '
              'test -n "$line" || continue; echo "${p##*/} $line"; done')
    result = docker_exec(container, ['sh', '-c', script], env=env, check=False)
    found = []
    for line in result.stdout.splitlines():
        pid, _, cmdline = line.partition(' ')
        if pid.isdigit() and any(needle in cmdline for needle in needles):
            found.append({'pid': pid, 'cmdline': cmdline})
    return found


def _product_gui_processes(container, env):
    """Live ATOK GUI/launcher processes (DicUT, PropertyAux, both launchers)."""
    return _proc_cmdlines(container, env, ('DicUTAux', 'PropertyAux',
                                           'atokx3-tool.py', 'dicut-gui-launcher.py',
                                           'propertyaux-launcher'))


def _snapshot_lingering(container, env, private, output, processes,
                        name='close-lingering-snapshot.txt'):
    """Preserve PID/state/wchan/fd/locks/window/flags before any cleanup."""
    lines = []
    for proc in processes:
        pid = proc['pid']
        lines.append(f"== pid {pid} cmdline={proc['cmdline']}")
        detail = docker_exec(container, ['sh', '-c',
            f'grep -E "^(State|Uid|Threads):" /proc/{pid}/status 2>/dev/null; '
            f'echo wchan=$(cat /proc/{pid}/wchan 2>/dev/null); '
            f'ls -l /proc/{pid}/fd 2>/dev/null'], env=env, check=False)
        lines.append(detail.stdout)
    lines.append('== /proc/locks\n' + docker_exec(
        container, ['sh', '-c', 'cat /proc/locks 2>/dev/null'], env=env, check=False).stdout)
    fcitx = read_text(private / 'fcitx.pid').strip()
    if fcitx.isdigit():
        lines.append('== fcitx env\n' + docker_exec(
            container, ['sh', '-c',
                        f'tr "\\0" "\\n" < /proc/{fcitx}/environ 2>/dev/null | '
                        f'grep -E "^(ATOK|DISPLAY|XDG|DBUS)"'], env=env, check=False).stdout)
    lines.append('== window tree\n' + docker_exec(
        container, ['xwininfo', '-root', '-tree'], env=env, check=False).stdout)
    container_log = read_text(output / 'container.log')
    lines.append('== container.log tail\n' + container_log[-2000:])
    text = '\n'.join(lines)
    (output / name).write_text(text, encoding='utf-8')
    return text[-4000:]


GUI_LOCK_PROBE = '''#!/usr/bin/env python3
"""Genuinely test the shared installed-GUI flock (never mere file existence)."""
import fcntl
import os
import sys

path = sys.argv[1] if len(sys.argv) > 1 else %r
fd = os.open(path, os.O_CREAT | os.O_RDWR, 0o600)
try:
    fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
except OSError:
    print('HELD')
    sys.exit(1)
print('FREE')
''' % GUI_LOCK_PATH


def _ensure_lock_probe(private):
    path = private / 'gui-lock-probe.py'
    if not path.exists():
        path.write_text(GUI_LOCK_PROBE, encoding='utf-8')
    return '/evidence/private/gui-lock-probe.py'


def _gui_lock_free(container, env, private):
    """True only when this process can really take the shared launcher flock."""
    script = _ensure_lock_probe(private)
    result = docker_exec(container, ['python3', script, GUI_LOCK_PATH], env=env, check=False)
    return 'FREE' in result.stdout


def _text_at(private, name):
    try:
        payload = json.loads(read_text(private / name))
    except (json.JSONDecodeError, ValueError):
        return None
    return payload.get('text') if isinstance(payload, dict) else None


def _build_entry(container, env):
    build = docker_exec(container, ['sh', '-c',
        'export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig; '
        'test -x /run/atok/native-xim-entry && exit 0; '
        'gcc -m32 -O2 /probe/native_xim_entry.c $(pkg-config --cflags --libs gtk+-2.0) '
        '-o /run/atok/native-xim-entry'], env=env, check=False)
    if build.returncode:
        raise RuntimeError(f'could not build the GTK2 XIM client:\n{build.stdout[-2000:]}')


def _launch_entry(container, env, private, title=ENTRY_WINDOW_TITLE, geometry=(40, 420),
                  text_name='entry-text.json', log_name='entry.log'):
    _build_entry(container, env)
    extra = ''
    if title:
        extra = ' ' + ' '.join(shlex.quote(str(part)) for part in (title, *geometry))
    docker_exec(container, ['sh', '-c',
                            'env -u GTK_MODULES -u GTK_PATH GTK_IM_MODULE=xim XMODIFIERS=@im=fcitx '
                            f'/run/atok/native-xim-entry /evidence/private/{text_name}{extra} '
                            f'>/evidence/{log_name} 2>&1 &'], env=env, check=False)


def _launch_second_entry(container, env, private):
    _launch_entry(container, env, private, title=SECOND_ENTRY_WINDOW_TITLE,
                  geometry=(620, 420), text_name='second-entry-text.json',
                  log_name='second-entry.log')


def _focus_client_entry(container, env, window):
    """Reactivate one ordinary client and click its single GtkEntry."""
    docker_exec(container, ['xdotool', 'windowactivate', '--sync', window], env=env, check=False)
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', window], env=env, check=False)
    geometry = _entry_geometry(container, env, window)
    if {'Width', 'Height', 'Absolute upper-left X', 'Absolute upper-left Y'} <= set(geometry):
        point = (geometry['Absolute upper-left X'] + geometry['Width'] // 2,
                 geometry['Absolute upper-left Y'] + 22)
        _click(container, env, point)
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', window], env=env, check=False)


def _type_commit(container, env, private, keys, description):
    """Type real XTest keys into the focused entry, Return-commit, read commits."""
    frame_mark = len(merged_frames(private))
    for key in keys:
        docker_exec(container, ['xdotool', 'key', '--clearmodifiers', key], env=env, check=False)
        time.sleep(0.15)
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Return'], env=env, check=False)
    wait_for(lambda: commits_after(merged_frames(private), frame_mark), 12,
             f'real-LE commit for {description}', None)
    time.sleep(0.5)
    return commits_after(merged_frames(private), frame_mark)


def _client_input(container, env, output, private, window, text_name, tag, expected_pid):
    """Focus one unchanged ordinary client, commit real input and mirror it.

    The passive GtkEntry mirror holds every commit the client has ever received,
    so a *reused* application (the same original client) is proven by the text
    this call actually added: the real-LE commit must be exactly what the widget
    gained between the before/after mirrors.  A client that never received the
    commit adds nothing and is still reported as a failure.
    """
    current_pid = _window_pid(container, env, window) if window else None
    if not (window and current_pid and expected_pid and current_pid == expected_pid):
        return False
    before = _text_at(private, text_name)
    if before is None:
        return False
    _focus_client_entry(container, env, window)
    _select_atokx3(container, private, env)
    time.sleep(0.5)
    try:
        commits = _type_commit(container, env, private, (INPUT_CHECK_ROMAJI[0], INPUT_CHECK_ROMAJI[1]), tag)
    except (TimeoutError, RuntimeError):
        return False
    _screenshot(container, env, output, tag)
    text = _text_at(private, text_name)
    return bool(text is not None and commits and commits[-1] and text == before + commits[-1])


def _entry_geometry(container, env, window):
    """Absolute geometry of the original ordinary client window."""
    info = docker_exec(container, ['xwininfo', '-id', window], env=env, check=False).stdout
    fields = {}
    for key in ('Width', 'Height', 'Absolute upper-left X', 'Absolute upper-left Y'):
        match = re.search(re.escape(key) + r':\s*(\d+)', info)
        if match:
            fields[key] = int(match.group(1))
    return fields


def _focus_original_entry(container, env, window):
    """Reactivate the *same* original ordinary client and click its GtkEntry.

    Nothing is launched or closed here: the original GTK2 application window
    must regain the X input focus (and thus the XIM focus) so the following real
    key events reach the pre-existing ordinary ATOK input context.  The click
    lands inside the single GtkEntry the client exposes.
    """
    # Move X focus away and back rather than assuming the window manager sent
    # FocusOut/FocusIn when it destroyed the DicUT toplevel. This is still the
    # same original client; it only makes the return-to-client focus transition
    # observable to the original XIM InputContext.
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', '0x21f'], env=env, check=False)
    time.sleep(0.2)
    docker_exec(container, ['xdotool', 'windowactivate', '--sync', window], env=env, check=False)
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', window], env=env, check=False)
    geometry = _entry_geometry(container, env, window)
    if {'Width', 'Height', 'Absolute upper-left X', 'Absolute upper-left Y'} <= set(geometry):
        point = (geometry['Absolute upper-left X'] + geometry['Width'] // 2,
                 geometry['Absolute upper-left Y'] + 22)
        _click(container, env, point)
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', window], env=env, check=False)


def _select_atokx3(container, private, env):
    address = read_text(private / 'dbus.address').strip()
    select_env = dict(env)
    if address:
        select_env['DBUS_SESSION_BUS_ADDRESS'] = address
    docker_exec(container, ['sh', '-c', 'fcitx5-remote -o; fcitx5-remote -s atokx3; fcitx5-remote -n'],
                env=select_env, check=False)


def _installed_launcher_argv(container, env):
    """The argv of a live installed standalone launcher, if one is running."""
    script = ('for p in /proc/[0-9]*/cmdline; do '
              'line=$(tr "\\0" " " < "$p" 2>/dev/null); '
              'case "$line" in *atokx3-tool.py*) echo "$line";; esac; done')
    result = docker_exec(container, ['sh', '-c', script], env=env, check=False)
    for line in result.stdout.splitlines():
        if 'atokx3-tool.py' in line:
            return line.strip()
    return None


def _worker_pid(container, env, worker_path):
    """The live real 32-bit worker process id, matched by its executable."""
    script = ('for p in /proc/[0-9]*; do '
              'test "$(readlink "$p/exe" 2>/dev/null)" = "' + worker_path + '" && echo "${p##*/}"; '
              'done')
    result = docker_exec(container, ['sh', '-c', script], env=env, check=False)
    for line in result.stdout.split():
        if line.isdigit():
            return int(line)
    return None


def _click(container, env, point):
    x, y = point
    docker_exec(container, ['xdotool', 'mousemove', '--sync', str(x), str(y), 'click', '1'], env=env)
    time.sleep(0.6)


def _point(window, clicks, name):
    """Window-relative click target resolved against the real client origin."""
    relative = clicks[name]
    return (window['x'] + relative[0], window['y'] + relative[1])


def _screenshot(container, env, output, name):
    """Xvfb root screenshot as calibration/evidence (best effort)."""
    docker_exec(container, ['sh', '-c',
                            f'xwd -root -silent -display :99 | xwdtopnm 2>/dev/null | pnmtopng '
                            f'> /evidence/gui-{name}.png 2>/dev/null || true'],
                env=env, check=False)


def _select_dictionary_set(container, env, output, window, clicks, name='dictionary',
                           tag='dictionary'):
    """Ask the genuine DicUT GUI to choose its advertised user dictionary.

    A fresh private store leaves the genuine ATOK dictionary selector empty on
    both the 登録 and 一覧編集 pages, so the genuine 実行/検索 never reach the
    real dictionary file.  The genuine 参照(D)… file chooser is opened with a
    pointer click and the dictionary the real LE advertises is picked with
    keyboard navigation; nothing is written into any widget by the runner.
    """
    _click(container, env, _point(window, clicks, name))
    _screenshot(container, env, output, f'{tag}-open')
    tree = docker_exec(container, ['xwininfo', '-root', '-tree'], env=env, check=False).stdout
    (output / f'{tag}-tree.txt').write_text(tree, encoding='utf-8')
    # The genuine chooser opens with its first entry (the user dictionary the
    # real LE advertises) already selected; Return confirms it without moving
    # the highlight onto a read-only system dictionary.
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Return'], env=env, check=False)
    time.sleep(0.8)
    _screenshot(container, env, output, f'{tag}-selected')


def _fill_field(container, env, private, point, text, output=None, tag='field'):
    """Fill one product field with real XTest key events and verify passively.

    The installed launcher forces ``GTK_IM_MODULE=xim`` on the product, so its
    entries consume ``Ctrl+V`` and an X11 clipboard paste never reaches the
    widget.  The literal fixture text is therefore delivered as real XTest key
    events.  This is only ever used for the fixture payload; the Japanese-input
    success claim comes from the ATOK-driven input check, never from this fill.
    Success is confirmed against the passive GTK2 widget readback rather than
    assumed.
    """
    _click(container, env, point)
    debug = []
    x, y = point
    for attempt in range(1, 4):
        docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'ctrl+a'], env=env, check=False)
        docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Delete'], env=env, check=False)
        time.sleep(0.3)
        cleared = gui_readback(private)
        _type_keys(container, env, text)
        time.sleep(0.4)
        typed = gui_readback(private)
        focus = docker_exec(container, ['xdotool', 'getwindowfocus'], env=env, check=False).stdout.strip()
        debug.append({'attempt': attempt, 'cleared': cleared, 'typed': typed,
                      'xfocus': focus, 'point': [x, y]})
        if output is not None:
            _screenshot(container, env, output, f'fill-{tag}-{attempt}')
        if any(text == entry for entry in typed):
            (private / f'fill-{tag}.json').write_text(
                json.dumps(debug, ensure_ascii=False, indent=2), encoding='utf-8')
            return True
        _click(container, env, point)
    (private / f'fill-{tag}.json').write_text(
        json.dumps(debug, ensure_ascii=False, indent=2), encoding='utf-8')
    return False


def _type_keys(container, env, text):
    docker_exec(container, ['xdotool', 'type', '--clearmodifiers', '--delay', '60', text], env=env)
    time.sleep(0.4)


def _drive(container, private, output, summary, args, target, paths, clicks):
    env = desktop_env(private)
    # Ordinary input context: a genuine 32-bit GTK2 XIM client.
    _launch_entry(container, env, private)
    wait_for(lambda: _entry_window(container, env) is not None, 20,
             'GTK2 XIM client window', output / 'entry.log')
    entry = _entry_window(container, env)
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', entry], env=env)
    docker_exec(container, ['xdotool', 'windowactivate', '--sync', entry], env=env, check=False)
    # Record the exact original ordinary client process+window so the post-GUI
    # phase can prove the same one (not a relaunch) survived the DicUT GUI.
    summary['original_client_window'] = entry
    summary['original_client_pid'] = _window_pid(container, env, entry)
    _select_atokx3(container, private, env)
    wait_for(lambda: normal_session_ready(merged_frames(private)), 25,
             'normal worker CREATE/FOCUS/DONE for the focused XIM client', fcitx_log(output, 1))
    frames = merged_frames(private)
    summary['real_fcitx_engine'] = normal_session_ready(frames)
    summary['real_le'] = any(e.get('aux') for e in frames)
    atomic_json(output / 'summary.json', summary)

    # Genuine Fcitx menu action: the test-only probe addon activates the
    # product action "atokx3-dicut" through the public Fcitx API.  The Engine
    # then owns launching the installed launcher, so a similar CLI argv can
    # never be mistaken for a menu activation.
    summary['gui_launch_method'] = 'installed_fcitx_action_activate_openDicUT'
    window = None
    action_log = ''
    # Poll for the *viewable* window as the primary success signal.  A recorded
    # activation is not enough: the product GUI must actually map a window, and
    # an activation the Engine refused (busy / no idle session) must be retried
    # by bumping the trigger generation.
    for generation in range(1, 7):
        (private / 'dicut-menu-trigger').write_text(f'{generation}\n', encoding='utf-8')
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            window = _find_dicut_window(container, env, output)
            if window is not None:
                break
            action_log = read_text(private / 'dicut-menu-action.log')
            if 'action_exists=false' in action_log:
                break  # genuinely unregistered: no point re-arming
            time.sleep(0.25)
        action_log = read_text(private / 'dicut-menu-action.log')
        if window is not None or 'action_exists=false' in action_log:
            break
    summary['menu_action_evidence'] = action_log.strip().splitlines()[-6:]
    summary['menu_action_registered'] = 'action_exists=true' in action_log
    summary['menu_action_triggered'] = bool('activate_complete=true' in action_log and window)
    if not summary['menu_action_registered']:
        raise RuntimeError('the installed DicUT Fcitx menu action "atokx3-dicut" is not registered '
                           '(menu probe record: ' + (action_log[-500:] or 'empty') + ')')
    if not summary['menu_action_triggered']:
        raise RuntimeError('the installed menu action did not launch the genuine DicUT GUI: '
                           + action_log[-500:] + read_text(output / 'container.log')[-1200:])
    summary['installed_launcher_argv'] = _installed_launcher_argv(container, env)
    record = menu_launcher_record(private)
    if record is not None:
        summary['gui_launcher_wrapper_argv'] = record.get('wrapper_argv')
        summary['gui_product_capture'] = str(product_capture(private, record['generation']))
    summary['window_map_state'] = window['map_state']
    summary['window_title'] = window['title']
    summary['window_width'] = window['width']
    summary['window_height'] = window['height']
    summary['window_geometry'] = [window['x'], window['y']]
    summary['real_gui'] = window['map_state'] == 'IsViewable'
    summary['fixture_word'] = target['word']
    _screenshot(container, env, output, 'startup')
    atomic_json(output / 'summary.json', summary)
    if args.stop_after in ('menu', 'window'):
        summary['phase'] = 'diagnostic_' + args.stop_after
        summary['blocked_reason'] = f'diagnostic stop after menu action/{args.stop_after}'
        atomic_json(output / 'summary.json', summary)
        raise SystemExit(0)

    frames = merged_frames(private)
    analysis = analyze_frames(frames)
    summary['worker_gui_role'] = analysis['worker_gui_role']
    summary['legacy_fresh_attestation_reused'] = analysis['legacy_fresh_attestation_reused']
    summary['worker_generations'] = len(worker_generations(private))
    argv = _latest_worker_argv(private)
    summary['worker_argv'] = argv
    summary['worker_native_dicut_arg'] = bool(argv and '--native-dicut' in argv)
    summary['installed_launcher_used'] = bool(
        summary['installed_launcher_argv'] and summary['real_gui']
        and summary['worker_gui_role'] == 'native_dicut')
    if summary['worker_gui_role'] != 'native_dicut':
        raise RuntimeError('the installed DicUT GUI did not use the explicit native DicUT worker role '
                           f'(analysis={analysis})')
    if not summary['installed_launcher_used']:
        raise RuntimeError('the installed standalone DicUT launcher was not observed launching the GUI: '
                           + str(summary['installed_launcher_argv']))
    atomic_json(output / 'summary.json', summary)

    # Let the product finish populating its dictionary-set controls and settle
    # the initial view before any pointer/key interaction.
    time.sleep(4.0)
    _screenshot(container, env, output, 'startup-settled')

    _registration_phase(container, env, output, summary, private, window, target, clicks)
    _close_and_confirm(container, env, output, summary, private, window,
                       summary['close_method'], clicks)
    if args.stop_after == 'close':
        summary['phase'] = 'diagnostic_close'
        summary['blocked_reason'] = 'diagnostic stop after the genuine DicUT close'
        atomic_json(output / 'summary.json', summary)
        raise SystemExit(0)
    if args.verify_settings_after_close:
        _verify_settings_after_close(container, env, output, summary, private)
    _conversion_phase(container, env, output, summary, private, target)
    _destroy_idle_recreate(container, env, output, summary, private)
    _worker_restart_persistence(container, env, output, summary, private, target, clicks, paths)


def _latest_worker_argv(private):
    for path in sorted(private.glob('worker-argv-*.json'),
                       key=lambda item: int(item.stem.rsplit('-', 1)[1]), reverse=True):
        try:
            return json.loads(path.read_text(encoding='utf-8'))
        except (OSError, json.JSONDecodeError):
            continue
    return None


def _registration_phase(container, env, output, summary, private, window, target, clicks):
    """Genuine XTest input check, then the genuine product registration+listing.

    The XTest input check runs *before* any fixture text is placed in the field
    and is cross-checked against the passive GTK2 widget readback.  The
    registration fields themselves are then filled with real XTest key events
    (the installed launcher forces ``GTK_IM_MODULE=xim`` so a clipboard paste is
    consumed by the input method): that is test-only registration plumbing, never
    claimed as Japanese input success.
    """
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', window['window']], env=env)
    _click(container, env, _point(window, clicks, 'registration_tab'))
    _screenshot(container, env, output, 'registration-tab')
    _click(container, env, _point(window, clicks, 'word'))
    _screenshot(container, env, output, 'registration-page')
    _select_atokx3(container, private, env)
    time.sleep(0.5)

    # --- genuine XTest key input, observed only passively -------------------
    frame_mark = len(merged_frames(private))
    _type_keys(container, env, INPUT_CHECK_ROMAJI)
    key_observed = any(e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_KEY
                       for e in merged_frames(private)[frame_mark:])
    # Return 確定 the ATOK preedit through the input method.  The genuine
    # registration fields must never receive Escape (the genuine DicUT window
    # hides itself on Escape), so the fixture fill below never sends Escape.
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Return'], env=env)
    try:
        wait_for(lambda: commits_after(merged_frames(private), frame_mark), 12,
                 'real-LE commit for the genuine XTest input check', fcitx_log(output, 1))
    except TimeoutError as error:
        raise RuntimeError('genuine XTest typing produced no real-LE commit in the DicUT GUI; '
                           'pressure-free input is withheld') from error
    time.sleep(0.5)
    _screenshot(container, env, output, 'input-commit')
    readback = gui_readback(private)
    gui_commits = commits_after(merged_frames(private), frame_mark)
    summary['gui_commits'] = gui_commits
    summary['gui_input_readback'] = readback
    summary['gui_input_source'] = 'XTest_key_events' if key_observed else None
    summary['commit_source'] = 'LE_IMM_COMMIT' if gui_commits else None
    matches = bool(key_observed and gui_commits
                   and any(text and text in readback for text in gui_commits))
    summary['gui_input_commit_matches_entry'] = matches
    atomic_json(output / 'summary.json', summary)
    if not matches:
        raise RuntimeError('the genuine XTest commit did not match the passively read GUI entry '
                           f'(key_observed={key_observed}, commits={gui_commits}, readback={readback})')
    summary['gui_window_present_after_input'] = _find_dicut_window(container, env, output) is not None
    if not summary['gui_window_present_after_input']:
        raise RuntimeError('the genuine DicUT GUI window vanished during the XTest input check; '
                           'the product session is no longer trustworthy')

    # --- test-only registration fixture fill + genuine register/list --------
    if not _fill_field(container, env, private, _point(window, clicks, 'word'), target['word'],
                       output, 'word'):
        raise RuntimeError('could not fill the genuine DicUT word field with real XTest key '
                           'events (passive readback never showed the fixture word)')
    if not _fill_field(container, env, private, _point(window, clicks, 'reading'), target['reading'],
                       output, 'reading'):
        raise RuntimeError('could not fill the genuine DicUT reading field with real XTest key '
                           'events (passive readback never showed the fixture reading)')
    _click(container, env, _point(window, clicks, 'pos'))
    _select_dictionary_set(container, env, output, window, clicks)
    _screenshot(container, env, output, 'registration-filled')
    _click(container, env, _point(window, clicks, 'execute'))
    time.sleep(3.0)
    _screenshot(container, env, output, 'registration-result')
    _click(container, env, _point(window, clicks, 'listing_tab'))
    _select_dictionary_set(container, env, output, window, clicks,
                           'dictionary_listing', 'dictionary-listing')
    _fill_field(container, env, private, _point(window, clicks, 'search'), target['reading'],
                output, 'search')
    _click(container, env, _point(window, clicks, 'search_button'))
    time.sleep(3.0)
    _screenshot(container, env, output, 'listing')
    # The genuine search reports completion with its own modal notice; dismiss
    # it through the genuine default button so the window can close normally.
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Return'], env=env, check=False)
    time.sleep(1.0)
    _screenshot(container, env, output, 'listing-confirmed')

    record = menu_launcher_record(private)
    if record is None:
        raise RuntimeError('no test-only GUI launcher wrapper record for the menu-launched DicUT GUI')
    capture_path = product_capture(private, record['generation'])
    capture = read_text(capture_path)
    summary['gui_product_capture'] = str(capture_path)
    try:
        decoded = registration.decode_registration_evidence(capture, target)
    except ValueError as error:
        summary['blocked_reason'] = f'genuine DicUT registration/list decoder rejected the capture: {error}'
        raise RuntimeError(summary['blocked_reason']) from error
    summary['registration'] = decoded
    summary['registration_source'] = 'genuine_DicUTAux'
    # The genuine register reply is captured as ``command=0x0520002c`` with the
    # reply command in ``ints[2]`` (0x0530002c); the shared decoder above has
    # already required exactly one successful one, so read that same evidence.
    ack = [frame for frame in registration.parse_capture_frames(capture)
           if frame['event'] == 'aux_reply' and frame['command'] == 0x0520002c
           and len(frame['ints']) == 6 and frame['ints'][2] == 0x0530002c and frame['ints'][4]]
    summary['registration_ack_observed'] = bool(ack)
    listed = decoded['listed_entry']
    summary['real_le_list_entry_matches'] = (listed['word'] == target['word']
                                             and listed['reading'] == target['reading'])
    atomic_json(output / 'summary.json', summary)


def _probe_settings_refusal(container, env, output, summary, private):
    """Activate the product settings action while an old GUI holds the lock.

    The test-only probe triggers the product's own ``atokx3-propertyaux`` action
    exactly like the status menu would.  When the shared lock is genuinely held
    the settings GUI must be refused: no settings window appears, and the
    installed launcher's own refusal text is preserved as the gate evidence.
    """
    (private / 'menu-trigger').write_text('1\n', encoding='utf-8')
    deadline = time.monotonic() + 15
    window = None
    launcher_logs_before = set(private.glob('gui-product-*.log'))
    while time.monotonic() < deadline:
        window = _find_propertyaux_window(container, env, output)
        if window is not None:
            break
        time.sleep(0.25)
    summary['propertyaux_after_dicut_started'] = bool(window is not None)
    summary['propertyaux_window'] = window
    summary['propertyaux_refusal_engine_log'] = read_text(output / 'fcitx-1.log')[-2000:]
    summary['propertyaux_refusal_action_log'] = read_text(private / 'menu-action.log')[-500:]
    summary['propertyaux_refusal_launcher_log'] = ''.join(
        read_text(path)[-800:] for path in
        sorted(set(private.glob('gui-product-*.log')) - launcher_logs_before))
    return window


def _close_and_confirm(container, env, output, summary, private, window, close_method, clicks):
    """Close the genuine DicUT GUI and read the *real* launcher/product status.

    ``close_method`` selects the exact close path.  ``wm_titlebar_button``
    performs a real XTest pointer click on the window-manager decoration's
    close button of the genuine toplevel (openbox on the private Xvfb);
    ``dicuit_exit_button`` performs a real XTest pointer click on the product's
    own bottom 終了 control (which hides the window directly and then sends its
    index-5 AUX Close SET).  Neither is ever replaced by a synthetic
    XDestroyWindow or a WM close message.  A window that merely disappears is
    not accepted as an exit: the launcher wrapper's recorded return code and an
    explicit lingering-process probe decide success.
    """
    if close_method == 'wm_titlebar_button':
        _click_titlebar_close(container, env, output, summary, window)
    elif close_method == 'dicuit_exit_button':
        attempts, relative = _click_exit_button(container, env, output, window, clicks)
        summary['exit_button_close_attempts'] = attempts
        summary['exit_button_close_point'] = relative
    else:
        docker_exec(container, ['xdotool', 'windowclose', window['window']], env=env, check=False)
    wait_for(lambda: _find_dicut_window(container, env, output) is None, 25,
             'menu-launched DicUT GUI window to close', output / 'container.log')
    summary['dicuit_window_after_close'] = _dicuit_window_state(container, env, output)
    record = menu_launcher_record(private)
    if record is None:
        raise RuntimeError('no test-only GUI launcher wrapper record for the menu-launched DicUT GUI')
    generation = record['generation']
    # The genuine standalone DicUT tool tears its session down a while after the
    # last window is destroyed, so allow the real process to finish and record
    # its true exit status rather than inferring anything from the window.  The
    # titlebar path gets a bounded window long enough for a hide-without-exit to
    # be observed as a genuine lingering product instead of a false timeout.
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        if 'returncode' in read_text(private / f'gui-launcher-{generation}.json'):
            break
        time.sleep(0.25)
    record = json.loads((private / f'gui-launcher-{generation}.json').read_text(encoding='utf-8'))
    summary['gui_launcher_records'] = gui_launcher_records(private)
    summary['gui_exit_status'] = record.get('returncode')
    lingering = _product_gui_processes(container, env)
    if lingering and 'returncode' not in record:
        summary['gui_product_lingering_after_close'] = True
        summary['close_diagnostic'] = _snapshot_lingering(container, env, private, output, lingering)
        # Downstream impact, observed rather than inferred: the product's own
        # registered settings action is activated while the old GUI still holds
        # the shared lock, and a genuine refusal (no settings window) plus the
        # launcher's own refusal message are recorded.
        _probe_settings_refusal(container, env, output, summary, private)
        atomic_json(output / 'summary.json', summary)
        raise RuntimeError('the genuine DicUT GUI window disappeared but its product/launcher process '
                           'is still alive, so the shared installed-GUI lock was never released: '
                           + json.dumps(lingering, ensure_ascii=False))
    summary['gui_product_lingering_after_close'] = bool(lingering)
    time.sleep(1.5)
    summary['fcitx_alive_after_gui_close'] = _fcitx_alive(container, private)
    if not summary['fcitx_alive_after_gui_close']:
        raise RuntimeError('Fcitx did not survive the genuine DicUT GUI close')
    if summary['gui_exit_status'] not in (0, 1):
        raise RuntimeError('the installed launcher/product did not exit cleanly on a normal GUI '
                           f"close: {summary['gui_exit_status']}")
    atomic_json(output / 'summary.json', summary)


def _verify_settings_after_close(container, env, output, summary, private):
    """Prove the shared GUI lock is free and settings + input still work.

    The settings GUI is opened through the *product* action
    ``atokx3-propertyaux`` (activated by the test-only probe addon through the
    public Fcitx API).  No runner-spawned launcher and no synthetic commit is
    used: the original ordinary client and a distinct second ordinary client
    must each commit real XTest input that the passive GTK2 mirror confirms.
    """
    wait_for(lambda: not _product_gui_processes(container, env), 20,
             'genuine DicUT product process exit (no lingering GUI)', output / 'container.log')
    summary['gui_lock_reacquired_after_dicut'] = _gui_lock_free(container, env, private)
    summary['gui_lock_probe'] = {'free': summary['gui_lock_reacquired_after_dicut'],
                                 'path': GUI_LOCK_PATH}
    atomic_json(output / 'summary.json', summary)
    if not summary['gui_lock_reacquired_after_dicut']:
        holders = _product_gui_processes(container, env)
        summary['close_diagnostic'] = _snapshot_lingering(container, env, private, output, holders)
        atomic_json(output / 'summary.json', summary)
        raise RuntimeError('the shared installed-GUI lock is still held after the DicUT close, so the '
                           'settings GUI would be refused: ' + json.dumps(holders, ensure_ascii=False))

    launchers_before = len(gui_launcher_records(private))
    (private / 'menu-trigger').write_text('1\n', encoding='utf-8')
    window = None
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        window = _find_propertyaux_window(container, env, output)
        if window is not None:
            break
        time.sleep(0.25)
    summary['propertyaux_after_dicut_started'] = bool(window is not None)
    summary['propertyaux_window'] = window
    atomic_json(output / 'summary.json', summary)
    if window is None:
        raise RuntimeError('the registered settings action "atokx3-propertyaux" did not open the '
                           'genuine GUI after the DicUT close: '
                           + read_text(private / 'menu-action.log')[-500:])
    _screenshot(container, env, output, 'propertyaux-open')

    _click_titlebar_close(container, env, output, summary, window,
                          title=PROPERTYAUX_WINDOW_TITLE,
                          attempts_key='propertyaux_titlebar_close_attempts',
                          extents_key='propertyaux_titlebar_close_frame_extents',
                          label='propertyaux-titlebar')
    wait_for(lambda: _find_propertyaux_window(container, env, output) is None, 25,
             'settings GUI window to close', output / 'container.log')
    records = gui_launcher_records(private)
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline and not any(
            'returncode' in record for record in records[launchers_before:]):
        time.sleep(0.25)
        records = gui_launcher_records(private)
    finished = [record for record in records[launchers_before:] if 'returncode' in record]
    summary['propertyaux_launcher_records'] = records[launchers_before:]
    summary['propertyaux_after_dicut_closed'] = bool(finished)
    summary['propertyaux_exit_status'] = finished[-1]['returncode'] if finished else None
    # Like the DicUT toplevel, a real WM close may only hide the settings window.
    # Preserve that state instead of reporting a clean exit that never happened.
    settings_lingering = _product_gui_processes(container, env)
    summary['propertyaux_lingering_after_close'] = bool(settings_lingering)
    if settings_lingering:
        summary['propertyaux_close_diagnostic'] = _snapshot_lingering(
            container, env, private, output, settings_lingering,
            name='propertyaux-close-lingering-snapshot.txt')
    atomic_json(output / 'summary.json', summary)
    if not (summary['propertyaux_after_dicut_closed']
            and summary['propertyaux_exit_status'] in (0, 1)):
        raise RuntimeError('the genuine settings GUI did not exit cleanly after the DicUT close: '
                           + json.dumps(summary['propertyaux_launcher_records'], ensure_ascii=False))
    wait_for(lambda: not _product_gui_processes(container, env), 20,
             'settings GUI process exit', output / 'container.log')

    # The *same* original ordinary client must still commit real input, and a
    # distinct second client must do the same; the foreground is handed back.
    entry = summary.get('original_client_window')
    original_pid = summary.get('original_client_pid')
    summary['original_client_after_settings'] = _client_input(
        container, env, output, private, entry, 'entry-text.json',
        'original-client-after-settings', original_pid)
    _launch_second_entry(container, env, private)
    wait_for(lambda: _second_window(container, env) is not None, 20,
             'second GTK2 XIM client window', output / 'second-entry.log')
    second = _second_window(container, env)
    second_pid = _window_pid(container, env, second)
    summary['second_client_window'] = second
    summary['second_client_pid'] = second_pid
    summary['second_client_pid_reused'] = bool(second_pid and original_pid and second_pid != original_pid)
    summary['second_client_window_reused'] = bool(second and entry and second != entry)
    _select_atokx3(container, private, env)
    summary['second_client_after_settings'] = _client_input(
        container, env, output, private, second, 'second-entry-text.json',
        'second-client-after-settings', second_pid)
    # Hand the foreground back and commit on the original client once more.
    summary['original_client_handoff_back'] = _client_input(
        container, env, output, private, entry, 'entry-text.json',
        'original-client-handoff-back', original_pid)
    summary['original_client_after_settings'] = bool(
        summary['original_client_after_settings'] and summary['original_client_handoff_back'])
    atomic_json(output / 'summary.json', summary)
    docker_exec(container, ['xdotool', 'windowclose', second], env=env, check=False)
    wait_for(lambda: _second_window(container, env) is None, 15,
             'second test client destroy', output / 'second-entry.log')


def _conversion_phase(container, env, output, summary, private, target):
    """Return to the *same* original ordinary application after DicUT closes.

    No client, Fcitx, or worker restart is permitted in this phase. The runner
    reactivates and clicks the original window to restore XIM focus; if its
    process/window disappeared, it fails instead of hiding that lifecycle loss
    by launching a replacement.
    """
    entry = summary.get('original_client_window')
    pid = summary.get('original_client_pid')
    current_window = _entry_window(container, env)
    current_pid = _window_pid(container, env, current_window) if current_window else None
    summary['original_client_window_after'] = current_window
    summary['original_client_pid_after'] = current_pid
    summary['original_client_window_reused'] = bool(entry and current_window == entry)
    summary['original_client_pid_reused'] = bool(pid and current_pid == pid)
    summary['original_client_alive_after_gui_close'] = bool(pid and _pid_alive(container, env, pid))
    summary['original_client_no_restart'] = bool(
        summary['original_client_window_reused'] and summary['original_client_pid_reused']
        and summary['original_client_alive_after_gui_close']
        and fcitx_generation(private) == 1 and len(worker_generations(private)) == 1)
    atomic_json(output / 'summary.json', summary)
    if not summary['original_client_no_restart']:
        raise RuntimeError('original ordinary GTK2 client did not survive DicUT close unchanged: '
                           f"window={entry}->{current_window}, pid={pid}->{current_pid}, "
                           f"alive={summary['original_client_alive_after_gui_close']}, "
                           f"fcitx_generation={fcitx_generation(private)}, "
                           f"worker_generations={len(worker_generations(private))}")

    # Use the original ordinary session, even if DicUT's close caused the
    # product to destroy/recreate that XIM context naturally. A new session is
    # acceptable only when the original application/window remains unchanged.
    prior_sessions = normal_sessions(merged_frames(private))
    if not prior_sessions:
        raise RuntimeError('no acknowledged ordinary XIM session exists for original client')
    events = merged_frames(private)
    gui_index = max([index for index, event in enumerate(events)
                     if event.get('type') in (WIRE_CREATE_NATIVE_DICUT, WIRE_DICUT_INITIAL,
                                               WIRE_DICUT_SET)] or [-1])
    if gui_index < 0:
        raise RuntimeError('no genuine DicUT worker traffic precedes the original-client return')
    focus_mark = len(events)
    _focus_original_entry(container, env, entry)
    _select_atokx3(container, private, env)
    # Either existing-context focus is observed, or a genuine ordinary CREATE
    # is acknowledged naturally for this still-same application. Do not trigger
    # an artificial CREATE by restarting the client.
    wait_for(lambda: focus_after(merged_frames(private), focus_mark)
             or any(e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_CREATE
                    and e.get('session') in normal_sessions(merged_frames(private))
                    for e in merged_frames(private)[focus_mark:]),
             15, "original GTK2 client's genuine XIM FOCUS/session after DicUT close",
             fcitx_log(output, 1))
    summary['original_client_focus_after_gui'] = focus_after(merged_frames(private), focus_mark)
    returned = merged_frames(private)[focus_mark:]
    candidates = [e.get('session') for e in returned
                  if e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_FOCUS
                  and e.get('session') in normal_sessions(merged_frames(private))]
    if not candidates:
        completed = {e.get('request') for e in merged_frames(private)
                     if e.get('direction') == 'worker_to_client' and e.get('type') == WIRE_DONE}
        candidates = [e.get('session') for e in returned
                      if e.get('direction') == 'client_to_worker' and e.get('type') == WIRE_CREATE
                      and e.get('request') in completed]
    if not candidates:
        raise RuntimeError('no acknowledged ordinary session followed original-client reactivation')
    session = candidates[-1]
    _screenshot(container, env, output, 'conversion-ready-original-client')
    # The original GtkEntry mirror already holds earlier commits (the client is
    # deliberately reused, never relaunched).  Record its pre-conversion text so
    # the post-conversion mirror can be compared on exactly what this real-LE
    # conversion appended, not on the accumulated buffer.
    baseline = entry_text(private)
    if baseline is None:
        raise RuntimeError('original ordinary GTK2 client has no passive widget mirror before conversion')
    frame_mark = len(merged_frames(private))
    for key in target['romaji']:
        docker_exec(container, ['xdotool', 'key', '--clearmodifiers', key], env=env)
        time.sleep(0.12)
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'space'], env=env)
    time.sleep(0.4)
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'shift+Right'], env=env)
    time.sleep(0.3)
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'shift+Left'], env=env)
    time.sleep(0.3)
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Return'], env=env)
    try:
        wait_for(lambda: commits_after(merged_frames(private), frame_mark), 12,
                 'real-LE conversion commit for the registered word', fcitx_log(output, 1))
    except TimeoutError as error:
        summary['conversion_debug'] = {
            'sessions': normal_sessions(merged_frames(private)), 'session': session,
            'gui_index': gui_index, 'frame_mark': frame_mark,
            'frames_total': len(merged_frames(private)), 'entry_text': entry_text(private),
        }
        atomic_json(output / 'summary.json', summary)
        raise RuntimeError('post-GUI conversion produced no real-LE commit') from error
    summary['conversion_commits'] = commits_after(merged_frames(private), frame_mark)
    summary['conversion_matches_registered_word'] = target['word'] in summary['conversion_commits']
    # ``normal_input_after_gui`` needs a real ordinary-session KEY/COMMIT ordered
    # after the genuine DicUT session *and* the commit must match what the fresh
    # passive GTK2 widget mirror of the ordinary entry gained in this action.
    mirror = entry_text(private)
    summary['entry_text_before_conversion'] = baseline
    summary['entry_text_after_conversion'] = mirror
    expected = summary['conversion_commits'][-1] if summary['conversion_commits'] else None
    appended = None
    if isinstance(baseline, str) and isinstance(mirror, str) and mirror.startswith(baseline):
        appended = mirror[len(baseline):]
    summary['conversion_appended_text'] = appended
    summary['normal_input_after_gui'] = bool(normal_input_after_gui(
        merged_frames(private), session, gui_index) and expected and appended == expected)
    summary['original_client_input_after_gui'] = original_client_input_after_gui(
        merged_frames(private), session, gui_index,
        window_reused=summary['original_client_window_reused'],
        pid_reused=summary['original_client_pid_reused'],
        alive=summary['original_client_alive_after_gui_close'],
        no_restart=summary['original_client_no_restart'],
        mirror=appended, expected=expected)
    atomic_json(output / 'summary.json', summary)


def _destroy_idle_recreate(container, env, output, summary, private):
    """Destroy the ordinary input context, wait an actual DESTROY frame and
    >10s idle, then recreate it and prove fresh input works.

    The stale entry-text mirror is unlinked before the new client starts and the
    fresh commit is compared with the *fresh* widget text, not a boolean commit
    alone.
    """
    entry = _entry_window(container, env)
    frame_mark = len(merged_frames(private))
    if entry:
        docker_exec(container, ['xdotool', 'windowclose', entry], env=env, check=False)
    wait_for(lambda: _entry_window(container, env) is None, 15,
             'ordinary XIM input-context destroy', output / 'entry.log')
    wait_for(lambda: any(event.get('direction') == 'client_to_worker'
                         and event.get('type') == WIRE_DESTROY
                         for event in merged_frames(private)[frame_mark:]), 14,
             'worker DESTROY frame for the destroyed ordinary context', fcitx_log(output, 1))
    docker_exec(container, ['rm', '-f', '/evidence/private/entry-text.json'], env=env, check=False)
    started = time.monotonic()
    time.sleep(11.5)
    summary['idle_seconds_after_context_destroy'] = time.monotonic() - started
    _launch_entry(container, env, private)
    wait_for(lambda: _entry_window(container, env) is not None, 20,
             'recreated GTK2 XIM client window', output / 'entry.log')
    entry = _entry_window(container, env)
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', entry], env=env)
    _select_atokx3(container, private, env)
    wait_for(lambda: normal_session_ready(merged_frames(private)), 25,
             'recreated ordinary input CREATE/FOCUS/DONE', fcitx_log(output, 1))
    frame_mark = len(merged_frames(private))
    for key in (INPUT_CHECK_ROMAJI[0], INPUT_CHECK_ROMAJI[1]):
        docker_exec(container, ['xdotool', 'key', '--clearmodifiers', key], env=env)
        time.sleep(0.2)
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Return'], env=env)
    wait_for(lambda: commits_after(merged_frames(private), frame_mark), 12,
             'ordinary input after context recreate', output / 'entry.log')
    fresh_commits = commits_after(merged_frames(private), frame_mark)
    time.sleep(0.4)
    fresh_text = entry_text(private)
    summary['entry_text_after_recreate'] = fresh_text
    summary['input_after_context_recreate'] = bool(
        fresh_commits and fresh_text and fresh_commits[-1] == fresh_text)
    atomic_json(output / 'summary.json', summary)


def _worker_restart_persistence(container, env, output, summary, private, target, clicks, paths):
    """Controlled Fcitx restart on the same store, then a fresh real-LE listing.

    The worker is never killed expecting the Engine to auto-restart it (which is
    unsupported and unrequested).  Instead the supervisor shuts Fcitx down
    normally, the old worker is observed EXIT 0, a genuinely new session starts
    on the SAME private store, and the new worker's real dictionary list is
    queried again through the genuine installed GUI.
    """
    worker_path = str(Path(paths['LIBDIR']) / 'atokx3/atok-worker')
    generation_before = len(worker_generations(private))
    fcitx_before = fcitx_generation(private)
    summary['restart_old_worker_generation'] = generation_before
    summary['restart_old_worker_pid'] = _worker_pid(container, env, worker_path)

    entry = _entry_window(container, env)
    if entry:
        docker_exec(container, ['xdotool', 'windowclose', entry], env=env, check=False)
    # Keep the gen-1 menu probe from re-firing the action as soon as the new
    # session sees an input context; the runner re-arms it explicitly below.
    (private / 'dicut-menu-trigger').write_text('0\n', encoding='utf-8')
    (private / 'menu-trigger').write_text('0\n', encoding='utf-8')
    (private / 'restart-fcitx').write_text('restart\n', encoding='utf-8')
    wait_for(lambda: fcitx_generation(private) == fcitx_before + 1, 40,
             'controlled Fcitx restart on the same private store', fcitx_log(output, fcitx_before + 1))
    next_generation = fcitx_before + 1
    summary['restart_fcitx_generation'] = next_generation
    wait_for(lambda: 'Loaded addon atokx3' in read_text(fcitx_log(output, next_generation)), 40,
             'real Fcitx atokx3 addon after restart', fcitx_log(output, next_generation))
    wait_for(lambda: 'Loaded addon atokx3dicutmenupprobe' in read_text(fcitx_log(output, next_generation)), 20,
             'DicUT menu probe addon after restart', fcitx_log(output, next_generation))
    wait_for(lambda: 'Loaded addon atokx3menupprobe' in read_text(fcitx_log(output, next_generation)), 20,
             'settings menu probe addon after restart', fcitx_log(output, next_generation))
    wait_for(lambda: worker_exit_status(private, generation_before) == 0, 30,
             'old native worker EXIT 0 on controlled Fcitx shutdown', fcitx_log(output, next_generation))
    summary['restart_old_worker_exit_status'] = worker_exit_status(private, generation_before)
    atomic_json(output / 'summary.json', summary)

    # A fresh ordinary context on the restarted Fcitx session is what makes the
    # real addon start its genuinely new native worker, so the new worker is
    # identified *after* that real session exists (never by waiting on the
    # Engine to spawn anything by itself).
    _launch_entry(container, env, private)
    wait_for(lambda: _entry_window(container, env) is not None, 20,
             'GTK2 XIM client on the restarted Fcitx session', output / 'entry.log')
    entry = _entry_window(container, env)
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', entry], env=env)
    docker_exec(container, ['xdotool', 'windowactivate', '--sync', entry], env=env, check=False)
    _select_atokx3(container, private, env)
    wait_for(lambda: len(worker_generations(private)) > generation_before, 30,
             'genuinely new native worker generation', fcitx_log(output, next_generation))
    wait_for(lambda: _worker_pid(container, env, worker_path) not in
             (None, summary['restart_old_worker_pid']), 30,
             'new native worker process id', fcitx_log(output, next_generation))
    # The new session must have served the ordinary client itself, so require
    # the *new* generation's own CREATE+FOCUS/DONE rather than the gen-1 frames.
    wait_for(lambda: latest_session_ready(private), 30,
             'ordinary input session on the new worker generation', fcitx_log(output, next_generation))
    summary['restart_new_worker_generation'] = len(worker_generations(private))
    summary['restart_new_worker_pid'] = _worker_pid(container, env, worker_path)
    summary['worker_pid_changed_on_restart'] = bool(
        summary['restart_old_worker_pid'] and summary['restart_new_worker_pid']
        and summary['restart_old_worker_pid'] != summary['restart_new_worker_pid'])
    atomic_json(output / 'summary.json', summary)

    docker_exec(container, ['rm', '-f', GUI_READBACK], env=env, check=False)
    launchers_before = len(gui_launcher_records(private))
    (private / 'dicut-menu-trigger').write_text('1\n', encoding='utf-8')
    window = None
    deadline = time.monotonic() + 25
    while time.monotonic() < deadline:
        window = _find_dicut_window(container, env, output)
        if window is not None:
            break
        time.sleep(0.25)
    if window is None:
        raise RuntimeError('the genuine menu action did not reopen the DicUT GUI on the new worker: '
                           + read_text(private / 'dicut-menu-action.log')[-500:])
    records = gui_launcher_records(private)
    if len(records) <= launchers_before:
        raise RuntimeError('post-restart DicUT GUI did not go through the test-only launcher wrapper')
    post_record = records[-1]
    summary['post_restart_gui_launcher_generation'] = post_record['generation']
    docker_exec(container, ['xdotool', 'windowfocus', '--sync', window['window']], env=env)
    _click(container, env, _point(window, clicks, 'listing_tab'))
    _select_dictionary_set(container, env, output, window, clicks,
                           'dictionary_listing', 'dictionary-listing-restart')
    _fill_field(container, env, private, _point(window, clicks, 'search'), target['reading'],
                output, 'search-restart')
    _click(container, env, _point(window, clicks, 'search_button'))
    time.sleep(3.0)
    _screenshot(container, env, output, 'listing-after-restart')
    docker_exec(container, ['xdotool', 'key', '--clearmodifiers', 'Return'], env=env, check=False)
    time.sleep(1.0)
    _screenshot(container, env, output, 'listing-after-restart-confirmed')
    listings = decode_listing_evidence(product_capture(private, post_record['generation']), target)
    summary['post_restart_listing'] = listings
    summary['real_le_list_after_restart_matches'] = bool(listings)
    summary['dictionary_survives_worker_restart'] = bool(
        summary.get('real_le_list_entry_matches')
        and summary['real_le_list_after_restart_matches']
        and summary['worker_pid_changed_on_restart']
        and summary['restart_old_worker_exit_status'] == 0)

    post_close_method = summary.get('close_method')
    summary['post_restart_close_method'] = post_close_method
    if post_close_method == 'wm_titlebar_button':
        # Finish the *second* genuine DicUT toplevel the same way the user does:
        # a real XTest pointer click on the WM decoration, never a synthetic
        # client-message close (which also triggered BadDrawable/GTK errors).
        _click_titlebar_close(container, env, output, summary, window,
                              attempts_key='post_restart_titlebar_close_attempts',
                              extents_key='post_restart_titlebar_close_frame_extents',
                              label='post-restart-titlebar')
    elif post_close_method == 'dicuit_exit_button':
        attempts, relative = _click_exit_button(container, env, output, window, clicks,
                                                label='post-restart-exit-button')
        summary['post_restart_exit_button_close_attempts'] = attempts
        summary['post_restart_exit_button_close_point'] = relative
    else:
        # Explicit legacy diagnostic path only; never the acceptance path.
        docker_exec(container, ['xdotool', 'windowclose', window['window']], env=env, check=False)
    wait_for(lambda: _find_dicut_window(container, env, output) is None, 25,
             'post-restart DicUT GUI window to close', output / 'container.log')
    summary['post_restart_dicuit_window_after_close'] = _dicuit_window_state(container, env, output)
    atomic_json(output / 'summary.json', summary)
    wait_for(lambda: 'returncode' in read_text(
        private / f"gui-launcher-{post_record['generation']}.json"), 60,
        'post-restart installed launcher/product exit status', output / 'container.log')
    post_final = json.loads((private / f"gui-launcher-{post_record['generation']}.json")
                            .read_text(encoding='utf-8'))
    summary['post_restart_gui_exit_status'] = post_final.get('returncode')
    summary['gui_launcher_records'] = gui_launcher_records(private)
    atomic_json(output / 'summary.json', summary)


def _fcitx_alive(container, private):
    pid = read_text(private / 'fcitx.pid').strip()
    if not pid.isdigit():
        return False
    return docker_exec(container, ['kill', '-0', pid], check=False).returncode == 0


def _finalize(summary, output, private, root, unrelated, home,
              controller_image, controller):
    frames = merged_frames(private)
    # ``real_le`` is first sampled right after the normal session is ready, which
    # can race the worker-log flush.  Re-affirm it from the complete frame set:
    # any genuine aux exchange is real-LE evidence (never a fabricated flag).
    if not summary.get('real_le'):
        summary['real_le'] = any(e.get('aux') for e in frames)
    (output / 'worker-frames.json').write_text(
        json.dumps(frames, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    analysis = analyze_frames(frames)
    summary['worker_generations'] = len(worker_generations(private))
    summary['worker_gui_role'] = analysis['worker_gui_role']
    summary['legacy_fresh_attestation_reused'] = analysis['legacy_fresh_attestation_reused']
    last_generation = len(worker_generations(private))
    if last_generation:
        summary['worker_exit_status'] = worker_exit_status(private, last_generation)
    summary['worker_native_dicut_arg'] = bool(
        (_latest_worker_argv(private) or []) and '--native-dicut' in (_latest_worker_argv(private) or []))

    uninstall_log = run_in_controller(controller_image, controller, [
        'python3', str(ROOT / 'tools/package/install_system.py'),
        '--root', str(root), '--uninstall', '--apply'])
    (output / 'uninstall.log').write_text(uninstall_log, encoding='utf-8')
    summary['uninstall_completed'] = 'PASS uninstalled' in uninstall_log
    summary['unrelated_files_preserved'] = unrelated.is_file()
    store = home / '.local/share/atokx3/le-store'
    private_store = (store.is_dir() and any(store.rglob('*'))
                     and store.stat().st_uid == os.getuid()
                     and not (store.stat().st_mode & 0o077))
    summary['private_store_preserved_on_uninstall'] = private_store
    summary['worker_argv'] = _latest_worker_argv(private)
    summary['fresh_private_store'] = bool(
        summary.get('fresh_store_absent_before_runtime') is True and private_store
        and (_latest_worker_argv(private) or []) and '--native-store' in (_latest_worker_argv(private) or []))
    summary['store_path'] = str(store)

    # Always enumerate exactly which acceptance observations are still missing,
    # so a blocked run states its remaining needs instead of only a reason.
    missing = []
    for key in CHECKER_BOOL_TRUE:
        if summary.get(key) is not True:
            missing.append(key)
    if summary['worker_gui_role'] != 'native_dicut':
        missing.append('worker_gui_role')
    if summary.get('registration_source') != 'genuine_DicUTAux':
        missing.append('registration_source')
    if summary.get('gui_input_source') != 'XTest_key_events':
        missing.append('gui_input_source')
    if summary.get('commit_source') != 'LE_IMM_COMMIT':
        missing.append('commit_source')
    if summary.get('gui_exit_status') not in (0, 1):
        missing.append('gui_exit_status')
    if summary.get('worker_exit_status') != 0:
        missing.append('worker_exit_status')
    idle = summary.get('idle_seconds_after_context_destroy')
    if not (isinstance(idle, (int, float)) and idle > 10):
        missing.append('idle_seconds_after_context_destroy')
    if summary.get('verify_settings_after_close'):
        for key in CLOSE_CHECKER_BOOL_TRUE:
            if summary.get(key) is not True:
                missing.append(key)
        for key in CLOSE_CHECKER_BOOL_FALSE:
            if summary.get(key) is not False:
                missing.append(key)
        if summary.get('close_method') not in ('wm_titlebar_button', 'dicuit_exit_button'):
            missing.append('close_method')
        if summary.get('propertyaux_exit_status') not in (0, 1):
            missing.append('propertyaux_exit_status')
    summary['unfulfilled'] = sorted(set(missing))

    if summary['phase'] not in ('blocked', 'bootstrap', 'diagnostic_window', 'diagnostic_menu',
                                'diagnostic_close'):
        if summary['unfulfilled']:
            summary['phase'] = 'blocked'
            summary['blocked_reason'] = 'acceptance observations missing: ' + ', '.join(summary['unfulfilled'])
        else:
            summary['phase'] = 'installed_dicut_pass'
            summary['blocked_reason'] = ''
    elif summary['phase'] == 'bootstrap':
        summary['phase'] = 'blocked'
        summary['blocked_reason'] = summary.get('blocked_reason') or 'bootstrap did not complete'
    atomic_json(output / 'summary.json', summary)


if __name__ == '__main__':
    main()
