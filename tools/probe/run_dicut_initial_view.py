#!/usr/bin/env python3
"""Run genuine DicUTAux against a fresh real-LE worker under container Xvfb."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import shlex
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))
from external_paths import assets, runtime as runtime_dir, test_image

PRODUCT = '/opt/atokx3/lib/client/xaux/DicUTAux'
GUI_IMAGE = os.environ.get('ATOK_DICUT_IMAGE', 'atok-dicut-xvfb:trixie')
RELAY_IMAGE = os.environ.get('ATOK_FCITX_TEST_IMAGE', 'atok-x3-fcitx5:resolute')


def initialization_evidence(gui_text, worker_text):
    """Correlate GUI traffic with the worker's decoded real-LE reply integers."""
    request_re = re.compile(
        r'PAUX_BRIDGE event=request id=(\d+) session=(\d+) type=(\d+) index=(\d+) '
        r'command=0x([0-9a-fA-F]+) ni=(\d+) ns=(\d+)(?: ints=([0-9,]*))?')
    reply_re = re.compile(
        r'PAUX_BRIDGE event=reply id=(\d+) session=(\d+) command=0x([0-9a-fA-F]+) ni=(\d+) ns=(\d+)')
    done_re = re.compile(
        r'PAUX_BRIDGE event=done id=(\d+) session=(\d+) command=0x([0-9a-fA-F]+) code=(\d+)')
    worker_re = re.compile(
        r'IPC_DIAG stage=aux_reply_ints request=(\d+) session=(\d+) cmd=0x([0-9a-fA-F]+) '
        r'ni=(\d+) ns=(\d+) ints=([0-9,]*)')
    requests = [m.groups() for m in request_re.finditer(gui_text)
                if m.group(3) == '13' and m.group(4) == '5'
                and (int(m.group(5), 16) & 0xffff0000) != 0x05200000]
    gui_replies = [m.groups() for m in reply_re.finditer(gui_text)]
    dones = [m.groups() for m in done_re.finditer(gui_text)]
    worker_replies = [m.groups() for m in worker_re.finditer(worker_text)]
    successful = []
    valid_negotiate = False
    pending = 0
    payload_metadata_complete = bool(requests) and all(request[7] is not None for request in requests)
    initial_shapes_valid = payload_metadata_complete
    for request in requests:
        req_id, session, _, _, command_hex, _, _, _ = request
        command = int(command_hex, 16)
        raw_ints = request[7]
        request_ints = [int(value) for value in raw_ints.split(',') if value] if raw_ints else []
        if raw_ints:
            values = request_ints
            ni, ns = int(request[5]), int(request[6])
            valid_shape = len(values) >= 3 and len(values) == ni and values[0] == ni and values[1] == ns and values[2] == command
            if command == 0xff200000:
                valid_shape = valid_shape and ni == 7 and ns == 0 and values[4] == 0
            elif command == 0xff200001:
                selector_shapes = {0x0c: 14, 0x04: 6, 0x01: 3, 0x05: 7}
                valid_shape = valid_shape and ni == 5 and len(values) == 5 and values[4] in selector_shapes and ns == selector_shapes[values[4]]
            elif command in (0xff200003, 0xff200010, 0xff200006):
                valid_shape = valid_shape and ni == 4 and ns == 0
            else:
                valid_shape = False
            initial_shapes_valid = initial_shapes_valid and valid_shape
        matching_gui = [r for r in gui_replies if r[0] == req_id and r[1] == session
                        and int(r[2], 16) == command]
        matching_done = [d for d in dones if d[0] == req_id and d[1] == session
                         and int(d[2], 16) == command and d[3] == '0']
        matching_worker = [w for w in worker_replies if w[0] == req_id and w[1] == session
                           and int(w[2], 16) == command]
        proved = False
        for gui_reply in matching_gui:
            gui_ni, gui_ns = int(gui_reply[3]), int(gui_reply[4])
            for worker_reply in matching_worker:
                worker_ni, worker_ns = int(worker_reply[3]), int(worker_reply[4])
                values = [int(value) for value in worker_reply[5].split(',') if value]
                if (worker_ni != len(values) or worker_ni != gui_ni or worker_ns != gui_ns
                        or len(values) < 3 or values[0] != worker_ni or values[1] != worker_ns
                        or values[2] != ((command + 0x00100000) & 0xffffffff)
                        or (request_ints and (len(request_ints) < 4 or len(values) < 4
                                              or values[3] != request_ints[3]))):
                    continue
                if command == 0xff200000:
                    if (worker_ni != 7 or worker_ns != 2 or values[2] != 0xff300000
                            or len(matching_done) != 1):
                        continue
                    valid_negotiate = True
                    proved = True
                    break
                if not matching_done:
                    continue
                proved = True
                break
            if proved:
                break
        if proved:
            successful.append(req_id)
        else:
            pending += 1
    initial_ids = {request[0] for request in requests if int(request[4], 16) != 0xff200000}
    rejected = len(re.findall(r'PAUX_BRIDGE event=error\b', gui_text))
    rejected += len(re.findall(r'PAUX_HOOK call=\d+ api=iiimcf_forward_event status=(?!0\b)\d+', gui_text))
    rejected += len(re.findall(r'IPC_DIAG stage=request_error\b', worker_text))
    return {
        'real_negotiate_reply': valid_negotiate,
        'real_initial_get_replies': len(initial_ids.intersection(successful)),
        'pending_initial_requests': pending,
        'unexpected_protocol_rejections': rejected,
        'initial_request_shapes_valid': initial_shapes_valid,
        'request_payload_metadata_complete': payload_metadata_complete,
        'worker_reply_ids': sorted(int(value) for value in successful),
        'request_count': len(requests),
        'request_metadata': [list(request) for request in requests],
        'reply_metadata': [list(reply) for reply in gui_replies],
        'done_metadata': [list(done) for done in dones],
    }


def relayed_initialization_evidence(gui_text, worker_text, service_text):
    """Prove GUI↔AuxService↔AsyncClient↔worker correlation through explicit relay maps."""
    gui_text = '\n'.join(dict.fromkeys(gui_text.splitlines()))
    direct = initialization_evidence(gui_text, worker_text)
    req_re = re.compile(r'PAUX_BRIDGE event=request id=(\d+) session=(\d+) type=13 index=5 command=0x([0-9a-fA-F]+) ni=(\d+) ns=(\d+) ints=([0-9,]+)')
    reply_re = re.compile(r'PAUX_BRIDGE event=reply id=(\d+) session=(\d+) command=0x([0-9a-fA-F]+) ni=(\d+) ns=(\d+)')
    done_re = re.compile(r'PAUX_BRIDGE event=done id=(\d+) session=(\d+) command=0x([0-9a-fA-F]+) code=(\d+)')
    map_re = re.compile(r'AUX_SERVICE_RELAY event=map gui_request=(\d+) gui_session=(\d+) worker_request=(\d+) worker_session=(\d+) tag=(\d+) command=0x([0-9a-fA-F]+) reply_sequence=(\d+)')
    worker_re = re.compile(r'IPC_DIAG stage=aux_reply_ints request=(\d+) session=(\d+) cmd=0x([0-9a-fA-F]+) ni=(\d+) ns=(\d+) ints=([0-9,]*)')
    requests = {m.group(1): m.groups() for m in req_re.finditer(gui_text)
                if (int(m[3], 16) & 0xffff0000) != 0x05200000}
    replies = [m.groups() for m in reply_re.finditer(gui_text)]
    dones = [m.groups() for m in done_re.finditer(gui_text)]
    maps = [m.groups() for m in map_re.finditer(service_text)]
    worker = [m.groups() for m in worker_re.finditer(worker_text)]
    proved, negotiate, pending = set(), False, 0
    for request_id, req in requests.items():
        gui_id, gui_session, cmd_hex, req_ni, req_ns, raw = req
        command = int(cmd_hex, 16)
        request_ints = [int(v) for v in raw.split(',')]
        matching_maps = [m for m in maps if m[0] == gui_id and m[1] == gui_session
                         and int(m[5], 16) == command and int(m[6]) == request_ints[3]]
        valid = False
        for mapping in matching_maps:
            _, _, worker_id, worker_session, _, _, sequence = mapping
            matching_worker = [w for w in worker if w[0] == worker_id and w[1] == worker_session
                               and int(w[2], 16) == command]
            matching_gui_reply = [r for r in replies if r[0] == gui_id and r[1] == gui_session
                                  and int(r[2], 16) == command]
            matching_done = [d for d in dones if d[0] == gui_id and d[1] == gui_session
                             and int(d[2], 16) == command and d[3] == '0']
            for wr in matching_worker:
                ni, ns = int(wr[3]), int(wr[4])
                vals = [int(v) for v in wr[5].split(',') if v]
                for gr in matching_gui_reply:
                    if (ni == len(vals) and int(gr[3]) == ni and int(gr[4]) == ns
                            and len(vals) >= 4 and vals[0] == ni and vals[1] == ns
                            and vals[2] == ((command + 0x00100000) & 0xffffffff)
                            and vals[3] == int(sequence) and len(matching_done) == 1):
                        valid = True
                        if command == 0xff200000:
                            negotiate = ni == 7 and ns == 2 and vals[2] == 0xff300000
                        break
                if valid:
                    break
            if valid:
                break
        if valid:
            proved.add(request_id)
        else:
            pending += 1
    expected = set(requests)
    maps = [mapping for mapping in maps if mapping[0] in expected]
    rejected = direct['unexpected_protocol_rejections']
    return {
        **direct,
        'real_negotiate_reply': negotiate,
        'real_initial_get_replies': len(proved - {rid for rid, item in requests.items() if int(item[2], 16) == 0xff200000}),
        'pending_initial_requests': pending,
        'unexpected_protocol_rejections': rejected,
        'gui_to_worker_mapping_verified': expected == proved and len(maps) == len(expected),
        'worker_reply_ids': sorted(int(m[2]) for m in maps),
        'worker_reply_sessions': sorted(int(m[3]) for m in maps),
        'relay_mapping_count': len(maps),
    }


def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def docker_image_id(image):
    result = subprocess.run(['docker', 'image', 'inspect', image, '--format', '{{.Id}}'],
                            text=True, capture_output=True, check=True, timeout=20)
    return result.stdout.strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output-dir', type=Path, required=True)
    parser.add_argument('--trace-startup', action='store_true', help='opt in to metadata-only strace and product-window observation')
    parser.add_argument('--via-aux-service', action='store_true')
    parser.add_argument('--normal-romaji', help='prime a normal input role in the same worker before DicUT startup')
    parser.add_argument('--normal-finalize', choices=('cancel', 'commit'), default='cancel')
    parser.add_argument('--normal-keep-focus', action='store_true')
    parser.add_argument('--capture-ui', action='store_true', help='opt-in Xvfb window tree/screenshot/OCR and registration payload capture')
    parser.add_argument('--capture-payload', action='store_true', help='opt-in raw DicUT reply payload capture without screenshots')
    parser.add_argument('--ui-click', action='append', default=[], metavar='X,Y', help='opt-in Xvfb root-coordinate click followed by screenshot/OCR')
    parser.add_argument('--register-fixture', type=Path, help='opt-in genuine GUI entry; fixture must be external JSON')
    parser.add_argument('--post-convert', action='store_true', help='after genuine GUI registration/listing, convert the same romaji in the normal role')
    args = parser.parse_args()
    if args.trace_startup and (args.capture_ui or args.capture_payload or args.ui_click or args.register_fixture):
        raise SystemExit('--trace-startup cannot be combined with payload, screenshot, click, or registration capture')
    if args.ui_click and not args.capture_ui:
        raise SystemExit('--ui-click requires --capture-ui')
    for point in args.ui_click:
        if not re.fullmatch(r'[0-9]{1,4},[0-9]{1,4}', point):
            raise SystemExit(f'invalid Xvfb click coordinate: {point}')
    if args.normal_romaji and (not args.via_aux_service or not re.fullmatch(r'[a-z]+', args.normal_romaji)):
        raise SystemExit('--normal-romaji requires --via-aux-service and lowercase ASCII')
    if (args.normal_finalize != 'cancel' or args.normal_keep_focus) and not (args.normal_romaji and args.via_aux_service):
        raise SystemExit('normal startup state options require --normal-romaji and --via-aux-service')
    if args.capture_ui and (not args.via_aux_service or not args.normal_romaji):
        raise SystemExit('--capture-ui requires same-worker --normal-romaji via AuxService')
    if args.register_fixture and not args.capture_ui:
        raise SystemExit('--register-fixture requires --capture-ui')
    if args.post_convert and not (args.normal_romaji and args.via_aux_service and args.capture_ui and args.register_fixture):
        raise SystemExit('--post-convert requires --normal-romaji, --via-aux-service, --capture-ui, and --register-fixture')
    fixture = None
    if args.register_fixture:
        fixture = args.register_fixture.expanduser().resolve(strict=True)
        if fixture == ROOT or ROOT in fixture.parents:
            raise SystemExit('registration fixture must be outside the repository')
        target = json.loads(fixture.read_text(encoding='utf-8'))
        if not all(isinstance(target.get(key), str) and target[key] for key in ('word', 'reading')):
            raise SystemExit('fixture requires nonempty word and reading strings')
    if os.getuid() != 1000:
        raise SystemExit('requires host UID 1000; do not remap worker UID')
    output = args.output_dir.expanduser().absolute()
    output.mkdir(parents=True, mode=0o700)
    if any(output.iterdir()):
        raise SystemExit(f'output directory must be new and empty: {output}')
    os.chmod(output, 0o700)
    external = assets()
    runtime = runtime_dir()
    stage = Path(os.environ.get('ATOK_DICUT_STAGE', ROOT / 'build/dicut-initial-ready-20261015-01')).expanduser().absolute()
    if stage.is_symlink() or not stage.is_dir() or stage.resolve(strict=True) != stage:
        raise SystemExit(f'selected DicUT stage must be a real non-symlink directory: {stage}')
    worker_binary = stage / 'worker/atok-worker'
    bridge = stage / 'propertyaux'
    addon_dir = stage / 'fcitx5'
    relay_binary = Path(os.environ.get('ATOK_DICUT_RELAY_BINARY', ROOT / 'build/dicut-check-20261015/test_dicut_relay')).expanduser().resolve(strict=True)
    essential = [addon_dir / 'atokx3.so', worker_binary, bridge / 'propertyaux-launcher',
                 bridge / 'libiiimcf.so.3', bridge / 'libiiimp.so.1']
    for item in (runtime, *essential):
        if not item.exists():
            raise SystemExit(f'missing prerequisite {item}')
    manifest = stage / 'SHA256SUMS'
    if not manifest.is_file():
        raise SystemExit(f'missing selected stage manifest: {manifest}')
    manifest_entries = set()
    for line in manifest.read_text().splitlines():
        expected, relative = line.split(maxsplit=1)
        relative = relative.lstrip('*')
        artifact = stage / relative
        manifest_entries.add(relative)
        if not artifact.is_file() or sha256_file(artifact) != expected:
            raise SystemExit(f'stage manifest mismatch: {artifact}')
    required_entries = {str(path.relative_to(stage)) for path in essential}
    if manifest_entries != required_entries:
        raise SystemExit(f'stage manifest must attest exactly the five essential artifacts; got {sorted(manifest_entries)}')
    private = Path(tempfile.mkdtemp(prefix='dicut-view-', dir='/tmp/opencode'))
    os.chmod(private, 0o700)
    sock_path = private / 'worker.sock'
    common = ['--rm', '--init', '--pull=never', '--network=none', '--read-only',
              '--cap-drop=ALL', '--security-opt=no-new-privileges', '--pids-limit=32',
              '--memory=512m', '--user=1000:1000', '--ulimit=core=0',
              '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000', '--env=HOME=/tmp',
              '--mount', f'type=bind,source={ROOT},target=/work,readonly',
              '--mount', f'type=bind,source={external / "root"},target=/product,readonly',
              '--mount', f'type=bind,source={external / "root/opt/atokx3"},target=/opt/atokx3,readonly',
              '--mount', f'type=bind,source={runtime},target=/opt/atokx3/lib/server,readonly',
              '--mount', f'type=bind,source={external / "root/etc/opt/atokx3"},target=/etc/opt/atokx3,readonly',
              '--mount', f'type=bind,source={ROOT / "tools/probe/passwd"},target=/etc/passwd,readonly',
              '--mount', f'type=bind,source={private},target=/ipc']
    worker_cmd = ['docker', 'run', *common,
                  '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700',
                  '--env=ATOK_DICUT_ALLOW_INITIAL_VIEW=1', '--env=ATOK_IPC_DIAG=1',
                  '--entrypoint=/lib32/ld-linux.so.2',
                  test_image(), '--library-path', '/lib32:/usr/lib32:/opt/atokx3/lib/server',
                  '/work/' + str(worker_binary.relative_to(ROOT)),
                  '/product/usr/lib/iiim/le/atokx3/atokx3.so', '/ipc/worker.sock']
    worker_log = (output / 'worker.log').open('x', encoding='utf-8')
    gui_log = (output / 'gui.log').open('x', encoding='utf-8')
    worker_proc = subprocess.Popen(worker_cmd, stdout=worker_log, stderr=subprocess.STDOUT)
    relay_proc = None
    service_log = None
    try:
        deadline = time.monotonic() + 20
        while not sock_path.exists():
            if worker_proc.poll() is not None or time.monotonic() >= deadline:
                raise RuntimeError(f'worker socket not created; see {output / "worker.log"}')
            time.sleep(.05)
        if args.via_aux_service:
            relay_sock = private / 'aux.sock'
            post_trigger = private / 'post.trigger'
            post_json = output / 'post-conversion.json'
            relay_cmd = ['docker', 'run', '--rm', '--init', '--pull=never', '--network=none', '--read-only',
                         '--cap-drop=ALL', '--security-opt=no-new-privileges', '--pids-limit=32',
                         '--memory=256m', '--user=1000:1000', '--ulimit=core=0',
                         '--mount', f'type=bind,source={ROOT},target=/work,readonly',
                         '--mount', f'type=bind,source={private},target=/ipc',
                         '--mount', f'type=bind,source={output},target=/evidence',
                         '--env=ATOK_IPC_DIAG=1', '--entrypoint=/work/' + str(relay_binary.relative_to(ROOT)),
                         RELAY_IMAGE, '/ipc/worker.sock', '/ipc/aux.sock']
            if args.normal_romaji:
                relay_cmd += [args.normal_romaji, '/evidence/normal-baseline.json', '/ipc/normal.ready']
                if args.post_convert:
                    relay_cmd += ['/ipc/post.trigger', '/evidence/post-conversion.json', '--hold-open']
                # Pass trial state as relay argv, never via inherited global environment.
                relay_cmd += ['--normal-finalize=' + args.normal_finalize]
                if args.normal_keep_focus:
                    relay_cmd += ['--normal-keep-focus']
            service_log = (output / 'aux-service.log').open('x', encoding='utf-8')
            relay_proc = subprocess.Popen(relay_cmd, stdout=service_log, stderr=subprocess.STDOUT)
            deadline = time.monotonic() + 20
            while not relay_sock.exists():
                if relay_proc.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError(f'AuxService relay socket not created; see {output / "aux-service.log"}')
                time.sleep(.05)
            if args.normal_romaji:
                ready = private / 'normal.ready'
                deadline = time.monotonic() + 30
                while not ready.exists():
                    if relay_proc.poll() is not None or time.monotonic() >= deadline:
                        raise RuntimeError(f'same-worker normal baseline did not finish; see {output / "aux-service.log"}')
                    time.sleep(.05)
        trace_dispatch = None
        if args.trace_startup:
            import importlib.util
            from unittest.mock import patch
            dicut_spec = importlib.util.spec_from_file_location('dicut_plan_for_xvfb', ROOT / 'tools/gui/dicut.py')
            dicut_module = importlib.util.module_from_spec(dicut_spec)
            dicut_spec.loader.exec_module(dicut_module)
            with patch.dict(os.environ, {'ATOK_DICUT_ALLOW_INITIAL_VIEW': '1',
                                         'ATOK_DICUT_STAGE': str(stage)}, clear=False):
                generated = dicut_module.command(str(private), 'atok-dicut-diagnostic-xvfb', ':99',
                                                 '/run/dicut/Xauthority', trace_startup=True)
            entrypoint = generated.index('--entrypoint=/bridge/propertyaux-launcher')
            trace_dispatch = shlex.join(generated[entrypoint + 2:])
        script = r'''set -eu
export DISPLAY=:99
mkdir -p /tmp/opencode
Xvfb :99 -screen 0 1280x900x24 -nolisten tcp -ac >/tmp/xvfb.log 2>&1 &
xpid=$!
app=
cleanup(){
  if test "${ATOK_DICUT_TRACE_STARTUP:-0}" = 1; then
    for proc in /proc/[0-9]*; do
      test "$(readlink "$proc/exe" 2>/dev/null || true)" = /opt/atokx3/lib/client/xaux/DicUTAux || continue
      kill -TERM "${proc##*/}" 2>/dev/null || true
    done
    test -z "$app" || wait "$app" 2>/dev/null || true
  else
    test -z "$app" || kill "$app" 2>/dev/null || true
    test -z "$app" || wait "$app" 2>/dev/null || true
  fi
  kill "$xpid" 2>/dev/null || true
  wait "$xpid" 2>/dev/null || true
}
trap cleanup EXIT INT TERM
for i in $(seq 1 100); do env -u LD_PRELOAD xdpyinfo >/dev/null 2>&1 && break; sleep .1; done
test -S /ipc/worker.sock
mkdir -p /tmp/home/.config /tmp/home/.cache /tmp/home/.local/share /tmp/runtime
chmod 700 /tmp/runtime
export HOME=/tmp/home XDG_CONFIG_HOME=/tmp/home/.config XDG_CACHE_HOME=/tmp/home/.cache XDG_DATA_HOME=/tmp/home/.local/share XDG_RUNTIME_DIR=/tmp/runtime
printf 'DICUT_RUNTIME phase=exec executable=%s DISPLAY=%s\n' /opt/atokx3/lib/client/xaux/DicUTAux "$DISPLAY" >&2
if test "${ATOK_DICUT_TRACE_STARTUP:-0}" = 1; then
  eval "$ATOK_DICUT_TRACE_DISPATCH" >/tmp/product.log 2>&1 &
else
  LD_PRELOAD=/bridge/libiiimcf.so.3 exec -a jp.co.justsystem.atokx3.DicUTAux /opt/atokx3/lib/client/xaux/DicUTAux >/tmp/product.log 2>&1 &
fi
app=$!
found=
for i in $(seq 1 200); do
  if ! kill -0 "$app" 2>/dev/null; then cat /tmp/product.log >&2; exit 23; fi
  windows=$(env -u LD_PRELOAD xwininfo -root -tree 2>/dev/null | awk '/DicUTAux|ATOK/ && $1 ~ /^0x/ {print $1}')
  for wid in $windows; do
    info=$(env -u LD_PRELOAD xwininfo -id "$wid" 2>/dev/null || true)
    map=$(printf '%s\n' "$info" | awk -F: '/Map State:/ {sub(/^ /,"",$2); print $2; exit}')
    width=$(printf '%s\n' "$info" | awk -F: '/Width:/ {gsub(/ /,"",$2); print $2; exit}')
    height=$(printf '%s\n' "$info" | awk -F: '/Height:/ {gsub(/ /,"",$2); print $2; exit}')
    if test -n "$map" && test -n "$width" && test -n "$height"; then
      printf '{"window_id":"%s","window_map_state":"%s","window_width":%s,"window_height":%s}\n' "$wid" "$map" "$width" "$height" >/evidence/window.json
    fi
    if test "$map" = IsViewable; then
      found=1; break
    fi
  done
  test "${found:-}" = 1 && break
  sleep .1
done
  if test "${found:-}" != 1; then
    if test "${ATOK_DICUT_TRACE_STARTUP:-0}" != 1; then env -u LD_PRELOAD xwininfo -root -tree >/evidence/window-tree.txt 2>&1 || true; fi
    cat /tmp/product.log >&2; exit 24
  fi
  sleep 2
  if test "${ATOK_DICUT_CAPTURE_UI:-0}" = 1; then
    capture_ui(){
      name=$1
      env -u LD_PRELOAD xwininfo -root -tree >"/evidence/$name-tree.txt" 2>&1 || true
      env -u LD_PRELOAD xprop -root _NET_ACTIVE_WINDOW WM_NAME >"/evidence/$name-root-properties.txt" 2>&1 || true
      env -u LD_PRELOAD xwd -root -silent | xwdtopnm | pnmtopng >"/evidence/$name.png"
      tesseract "/evidence/$name.png" stdout -l jpn+eng tsv >"/evidence/$name-ocr.tsv" 2>"/evidence/$name-ocr.stderr" || true
    }
    capture_ui startup
    step=0
    for point in ${ATOK_DICUT_UI_CLICKS:-}; do
      x=${point%,*}; y=${point#*,}; step=$((step+1))
      xdotool mousemove --sync "$x" "$y" click 1
      sleep 1
      capture_ui "click-$step"
    done
     if test -n "${ATOK_DICUT_REGISTER_FIXTURE:-}"; then
      word=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))["word"])' "$ATOK_DICUT_REGISTER_FIXTURE")
      reading=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1], encoding="utf-8"))["reading"])' "$ATOK_DICUT_REGISTER_FIXTURE")
      # Screenshot-derived Xvfb hit targets; text enters through X11 clipboard only.
      xdotool mousemove --sync 610 557 click 1
      printf '%s' "$word" | xclip -selection clipboard -loops 1
      xdotool key ctrl+v
      xdotool mousemove --sync 610 587 click 1
      printf '%s' "$reading" | xclip -selection clipboard -loops 1
      xdotool key ctrl+v
      xdotool mousemove --sync 340 744 click 1
      sleep 1
      capture_ui registration-form
      xdotool mousemove --sync 862 490 click 1
      sleep 3
      capture_ui registration-result
      xdotool mousemove --sync 365 404 click 1
       sleep 2
       capture_ui listing-after-registration
       if test "${ATOK_DICUT_POST_CONVERT:-0}" = 1; then
         : >/evidence/gui-registration-done
         for i in $(seq 1 600); do
           test -f /evidence/post-conversion.json && break
           kill -0 "$app" 2>/dev/null || { echo 'DicUT exited before post-conversion completed' >&2; cat /tmp/product.log >&2; exit 25; }
           sleep .1
         done
         test -f /evidence/post-conversion.json || { echo 'post-conversion evidence wait timed out' >&2; cat /tmp/product.log >&2; exit 26; }
       fi
       xdotool mousemove --sync 500 582 click 1
      printf '%s' "$reading" | xclip -selection clipboard -loops 1
      xdotool key ctrl+v
      xdotool mousemove --sync 750 582 click 1
       sleep 3
       capture_ui listing-search-after-registration
       xdotool mousemove --sync 640 715 click 1
       sleep 1
        capture_ui listing-search-confirmed
      fi
   fi
  if test "${ATOK_DICUT_TRACE_STARTUP:-0}" != 1; then cat /tmp/product.log; fi
cp /tmp/xvfb.log /evidence/xvfb.log
if kill -0 "$app" 2>/dev/null; then
  if test "${ATOK_DICUT_TRACE_STARTUP:-0}" = 1; then
    for proc in /proc/[0-9]*; do
      test "$(readlink "$proc/exe" 2>/dev/null || true)" = /opt/atokx3/lib/client/xaux/DicUTAux || continue
      kill -TERM "${proc##*/}" 2>/dev/null || true
    done
    wait "$app" || true
    app=
  else
    kill "$app" 2>/dev/null || true
    wait "$app" || true
  fi
else
  printf 'DICUT_RUNTIME event=app_already_exited pid=%s\n' "$app" >&2
  if wait "$app"; then app_status=0; else app_status=$?; fi
  printf 'DICUT_RUNTIME event=app_exit_status status=%s\n' "$app_status" >&2
  if test -s /tmp/product.log; then cat /tmp/product.log; fi
fi
if test "${ATOK_DICUT_TRACE_STARTUP:-0}" = 1 && test -s /tmp/product.log; then cat /tmp/product.log; fi
trap - EXIT
kill "$xpid"; wait "$xpid" || true
'''
        gui_cmd = ['docker', 'run', '--rm', '--init', '--pull=never', '--network=none',
                   '--read-only', '--cap-drop=ALL', '--security-opt=no-new-privileges',
                   '--pids-limit=32', '--memory=512m', '--user=1000:1000', '--ulimit=core=0',
                   '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000',
                   '--tmpfs=/tmp/home:rw,nosuid,nodev,size=8m,uid=1000,gid=1000',
                   '--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700',
                   '--env=HOME=/tmp/home', '--env=LANG=C.UTF-8',
                   '--env=GTK_IM_MODULE=gtk-im-context-simple', '--env=XMODIFIERS=@im=none',
                    '--env=ATOK_DICUT_ALLOW_INITIAL_VIEW=1', '--env=ATOK_AUX_TOOL=DicUTAux',
                     '--env=ATOK_IPC_DIAG=1',
                     *(('--env=ATOK_DICUT_TRACE_STARTUP=1',) if args.trace_startup else ()),
                     *((f'--env=ATOK_DICUT_TRACE_DISPATCH={trace_dispatch}',) if args.trace_startup else ()),
                     *(('--env=ATOK_DICUT_POST_CONVERT=1',) if args.post_convert else ()),
                     *(('--env=ATOK_DICUT_CAPTURE_PAYLOAD=1',) if args.capture_ui or args.capture_payload else ()),
                     *(('--env=ATOK_DICUT_CAPTURE_UI=1',) if args.capture_ui else ()),
                    *(('--env=ATOK_DICUT_UI_CLICKS=' + ' '.join(args.ui_click),) if args.ui_click else ()),
                    *(('--env=ATOK_AUX_SOCKET=/ipc/aux.sock',) if args.via_aux_service else ('--env=PAUX_WORKER_SOCKET=/ipc/worker.sock',)),
                   '--env=DBUS_SESSION_BUS_ADDRESS=unix:path=/tmp/dicut-no-session-bus',
                   '--env=LD_LIBRARY_PATH=/bridge:/opt/atokx3/lib/client:/legacy/usr/lib/i386-linux-gnu:/legacy/usr/lib:/product/usr/lib',
                   '--mount', f'type=bind,source={external / "root/opt/atokx3"},target=/opt/atokx3,readonly',
                   '--mount', f'type=bind,source={external / "root/etc/opt/atokx3"},target=/etc/opt/atokx3,readonly',
                   '--mount', f'type=bind,source={external / "root"},target=/product,readonly',
                   '--mount', f'type=bind,source={runtime},target=/opt/atokx3/lib/server,readonly',
                    '--mount', f'type=bind,source={bridge},target=/bridge,readonly',
                    *(('--mount', f'type=bind,source={ROOT / "tools/gui/dicut-startup-diagnostics.sh"},target=/dicut-startup-diagnostics.sh,readonly')
                      if args.trace_startup else ()),
                    '--mount', f'type=bind,source={private},target=/ipc,readonly',
                      '--mount', f'type=bind,source={output},target=/evidence',
                    *(('--mount', f'type=bind,source={fixture},target=/fixture/target.json,readonly',
                       '--env=ATOK_DICUT_REGISTER_FIXTURE=/fixture/target.json') if fixture else ()),
                    '--mount', f'type=bind,source={ROOT / "tools/probe/passwd"},target=/etc/passwd,readonly',
                    '--entrypoint=/bridge/propertyaux-launcher',
                    (os.environ.get('ATOK_DICUT_DIAGNOSTIC_IMAGE', 'atok-dicut-runtime:trixie-diagnostic')
                     if args.trace_startup else GUI_IMAGE),
                   '/bin/bash', '-c', script]
        gui_proc = subprocess.Popen(gui_cmd, stdout=gui_log, stderr=subprocess.STDOUT)
        if args.post_convert:
            gui_done = output / 'gui-registration-done'
            gui_deadline = time.monotonic() + 90
            while not gui_done.is_file():
                if gui_proc.poll() is not None:
                    raise RuntimeError(f'GUI/Xvfb container exited {gui_proc.returncode} before registration finished; see {output / "gui.log"}')
                if time.monotonic() >= gui_deadline:
                    raise RuntimeError(f'GUI registration phase timed out; see {output}')
                time.sleep(.05)
        if args.post_convert:
            post_trigger.write_text('start\n', encoding='ascii')
            post_deadline = time.monotonic() + 30
            while not post_json.is_file():
                if relay_proc.poll() is not None:
                    raise RuntimeError(f'post-conversion relay exited {relay_proc.returncode}; evidence retained at {output}')
                if time.monotonic() >= post_deadline:
                    raise RuntimeError(f'post-conversion evidence timeout; evidence retained at {output}')
                time.sleep(.05)
            try:
                post_data = json.loads(post_json.read_text(encoding='utf-8'))
            except (OSError, json.JSONDecodeError) as error:
                raise RuntimeError(f'invalid post-conversion evidence; evidence retained at {output}: {error}') from error
            if post_data.get('session') != 100 or post_data.get('source') != 'LE_IMM_COMMIT' or len(post_data.get('steps', [])) != len(args.normal_romaji) + 4:
                raise RuntimeError(f'incomplete post-conversion evidence; evidence retained at {output}')
        try:
            gui_status = gui_proc.wait(timeout=30)
        except subprocess.TimeoutExpired as error:
            raise RuntimeError(f'GUI/Xvfb container did not exit after post-conversion; evidence retained at {output}') from error
        if gui_status:
            raise RuntimeError(f'GUI/Xvfb container exited {gui_status}; see {output / "gui.log"}')
    finally:
        if relay_proc is not None and relay_proc.poll() is None:
            relay_proc.terminate()
            try:
                relay_proc.wait(timeout=8)
            except subprocess.TimeoutExpired:
                relay_proc.kill(); relay_proc.wait()
        if service_log:
            service_log.close()
        if worker_proc.poll() is None:
            worker_proc.terminate()
            try:
                worker_proc.wait(timeout=8)
            except subprocess.TimeoutExpired:
                worker_proc.kill(); worker_proc.wait()
        worker_log.close(); gui_log.close()
        shutil.rmtree(private)
    gui_text = (output / 'gui.log').read_text(errors='replace')
    worker_text = (output / 'worker.log').read_text(errors='replace')
    service_text = (output / 'aux-service.log').read_text(errors='replace') if args.via_aux_service else ''
    evidence = (relayed_initialization_evidence(gui_text, worker_text, service_text)
                if args.via_aux_service else initialization_evidence(gui_text, worker_text))
    if args.trace_startup:
        worker_initial = len(re.findall(r'IPC_DIAG stage=dispatch request=\d+ session=\d+ type=DICUT_INITIAL', worker_text))
        worker_done = len(re.findall(r'IPC_DIAG stage=done_send request=\d+ session=\d+ type=DICUT_INITIAL', worker_text))
        service_initial = len(re.findall(r'component=gui event=frame id=\d+ session=\d+ type=13', service_text))
        viewable = bool(re.search(r'DICUT_DIAG event=window .*map_state=IsViewable', gui_text))
        process_start = bool(re.search(r'DICUT_DIAG event=process_start pid=\d+', gui_text))
        process_exit = bool(re.search(r'DICUT_DIAG event=process_exit pid=\d+ exit_status=\d+', gui_text))
        evidence = {'metadata_only': True, 'worker_initial_requests': worker_initial,
                    'worker_initial_done': worker_done, 'auxservice_initial_requests': service_initial,
                    'window_is_viewable': viewable, 'product_process_start': process_start,
                    'product_process_exit': process_exit}
    registration_frames = [line for line in gui_text.splitlines()
                           if line.startswith('DICUT_CAPTURE event=aux_request ') and 'command=0x0520002c' in line]
    registration_reply_rows = []
    reply_diag = re.compile(r'IPC_DIAG stage=aux_reply_ints request=(\d+) session=(\d+) cmd=0x([0-9a-fA-F]+) ni=(\d+) ns=(\d+) ints=([0-9,]*)')
    for match in reply_diag.finditer(worker_text):
        if int(match.group(3), 16) == 0x0520002c:
            values = [int(value) for value in match.group(6).split(',') if value]
            registration_reply_rows.append({
                'worker_request': int(match.group(1)), 'worker_session': int(match.group(2)),
                'reply_command': int(match.group(3), 16), 'integer_count': int(match.group(4)),
                'string_count': int(match.group(5)), 'integers': values,
                'observed_status_slot': values[4] if len(values) > 4 else None,
            })
    count = evidence.get('real_initial_get_replies', 0)
    if args.trace_startup:
        if (evidence['worker_initial_requests'] < 6 or evidence['worker_initial_done'] < 6
                or evidence['auxservice_initial_requests'] < 6 or not evidence['window_is_viewable']
                or not evidence['product_process_start'] or not evidence['product_process_exit']):
            raise RuntimeError(f'incomplete diagnostic-wrapper evidence {evidence}; see {output}')
    elif (not evidence['real_negotiate_reply'] or count < 6 or evidence['pending_initial_requests']
          or evidence['unexpected_protocol_rejections'] or not evidence['initial_request_shapes_valid']):
        raise RuntimeError(f'incomplete/non-real initialization evidence {evidence}; see {output}')
    if args.via_aux_service and not args.trace_startup and not evidence.get('gui_to_worker_mapping_verified'):
        raise RuntimeError(f'AuxService GUI↔worker relay mapping is incomplete: {evidence}; see {output}')
    if 'DICUT_RUNTIME phase=exec executable=' + PRODUCT not in gui_text:
        raise RuntimeError('genuine DicUT executable invocation marker missing')
    metadata = json.loads((output / 'window.json').read_text())
    summary = {
        'product_executable': PRODUCT, 'aux_index': 5, 'real_gui': True, 'real_le': True,
        'fresh_tmpfs': True, 'network_none': True, 'product_readonly': True,
        'host_display_used': False, **metadata, **evidence,
        'via_aux_service': args.via_aux_service,
        'same_worker_normal_baseline': json.loads((output / 'normal-baseline.json').read_text()) if args.normal_romaji else None,
        'normal_finalize': args.normal_finalize if args.normal_romaji else None,
        'normal_keep_focus': args.normal_keep_focus if args.normal_romaji else None,
        'post_conversion_json': str(post_json) if args.post_convert else None,
        'post_conversion': post_data if args.post_convert else None,
        'ui_capture_opt_in': args.capture_ui,
        'payload_capture_opt_in': args.capture_ui or args.capture_payload,
        'generated_trace_dispatch': bool(trace_dispatch),
        'generated_trace_dispatch_sha256': hashlib.sha256(trace_dispatch.encode()).hexdigest() if trace_dispatch else None,
        'trace_output_destination': '/dev/stderr' if args.trace_startup else None,
        'gui_registration_attempted': bool(fixture),
        'registration_source': 'genuine_DicUTAux' if registration_frames else None,
        'registration_request_capture_count': len(registration_frames),
        'registration_request_metadata': registration_frames,
        'registration_reply_metadata': registration_reply_rows,
        'relay_implementation': 'AuxService+AsyncClient test fixture; Engine not loaded' if args.via_aux_service else None,
        'stage_directory': str(stage),
        'stage_artifact_sha256': {str(path.relative_to(stage)): sha256_file(path) for path in essential},
        'worker_image_id': docker_image_id(test_image()),
        'gui_image_id': docker_image_id(os.environ.get('ATOK_DICUT_DIAGNOSTIC_IMAGE', 'atok-dicut-runtime:trixie-diagnostic')
                                        if args.trace_startup else GUI_IMAGE),
        'relay_image_id': docker_image_id(RELAY_IMAGE) if args.via_aux_service else None,
        'gui_log_sha256': hashlib.sha256(gui_text.encode()).hexdigest(),
        'worker_log_sha256': hashlib.sha256(worker_text.encode()).hexdigest(),
        'aux_service_log_sha256': hashlib.sha256(service_text.encode()).hexdigest() if args.via_aux_service else None,
        'window_json_sha256': sha256_file(output / 'window.json'),
        'cleanup': 'GUI/Xvfb process stopped; worker container terminated; no product Stop/DONE claimed',
    }
    (output / 'summary.json').write_text(json.dumps(summary, indent=2) + '\n')
    if args.trace_startup:
        print(f'PASS genuine DicUTAux Xvfb view; metadata-only trace and {evidence["worker_initial_done"]} worker initial requests recorded; evidence: {output}')
    else:
        print(f'PASS genuine DicUTAux initial view and {count} real-LE initial replies; evidence: {output}')


if __name__ == '__main__':
    main()
