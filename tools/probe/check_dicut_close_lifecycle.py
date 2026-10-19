#!/usr/bin/env python3
"""Public GTK2 lifecycle contract for the DicUT-only preload bridge.

Compiles ``tests/probe/test_dicut_close_lifecycle.c`` inside the isolated 32-bit
GTK2 image and runs every mode against an already-built bridge.  The fixture is
a synthetic GTK2 application: it emits the real public ``delete-event`` signal
and never fabricates a product IPC reply.

  * ``main``       : the bridge must let ``gtk_main`` return *without* destroying
                     the widget tree, so the application's own post-main cleanup
                     performs the destroy (a hide-only exit, or a premature
                     destroy during the loop, is a fail).
  * ``modal``      : a transient dialog close must never finish the main window.
  * ``startup``    : hiding/re-showing the main window at startup must not quit.
  * ``propertyaux``: ATOK_AUX_TOOL=PropertyAux must never install the bridge.
  * ``optout``     : ATOK_DICUT_EXIT_ON_CLOSE=0 must never install the bridge.

No product asset, dictionary or user string is read; the fixture and the bridge
are the only inputs and nothing is written into the repository.
"""
import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
# mode -> (ATOK_AUX_TOOL, ATOK_DICUT_EXIT_ON_CLOSE or None, expected return code)
MODES = (
    ('main', 'DicUTAux', '1', 0),
    ('modal', 'DicUTAux', '1', 0),
    ('startup', 'DicUTAux', '1', 0),
    ('propertyaux', 'PropertyAux', '1', 0),
    ('optout', 'DicUTAux', '0', 0),
)

CONTAINER_SCRIPT = r'''
set -eu
export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig
gcc -m32 -std=c11 -Wno-deprecated-declarations /repo/tests/probe/test_dicut_close_lifecycle.c \
    $(pkg-config --cflags --libs gtk+-2.0) -o /tmp/close-fixture
Xvfb :98 -screen 0 800x600x24 >/tmp/xvfb.log 2>&1 &
XPID=$!
trap 'kill $XPID 2>/dev/null || true' EXIT
sleep 1
run_mode() {
    name="$1"; tool="$2"; gate="$3"; rc=0
    if [ "$gate" = none ]; then
        env -u ATOK_DICUT_EXIT_ON_CLOSE \
            DISPLAY=:98 LD_PRELOAD=/bridge/libiiimcf.so.3 ATOK_AUX_TOOL="$tool" \
            /tmp/close-fixture "$name" 2>"/tmp/fixture-$name.err" || rc=$?
    else
        DISPLAY=:98 LD_PRELOAD=/bridge/libiiimcf.so.3 ATOK_AUX_TOOL="$tool" \
            ATOK_DICUT_EXIT_ON_CLOSE="$gate" \
            /tmp/close-fixture "$name" 2>"/tmp/fixture-$name.err" || rc=$?
    fi
    printf 'MODE %s rc=%s\n' "$name" "$rc"
}
run_mode main DicUTAux 1
run_mode modal DicUTAux 1
run_mode startup DicUTAux 1
run_mode propertyaux PropertyAux 1
run_mode optout DicUTAux 0
'''


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bridge', type=pathlib.Path, required=True,
                        help='directory with the built propertyaux bridge artifacts')
    parser.add_argument('--image', default='atok-installed-gtk2:resolute')
    args = parser.parse_args()

    bridge = args.bridge.expanduser().resolve(strict=True)
    for name in ('libiiimcf.so.3', 'libiiimp.so.1', 'propertyaux-launcher'):
        if not (bridge / name).is_file():
            raise SystemExit(f'bridge artifact missing: {bridge / name}')
    command = [
        'docker', 'run', '--rm', '--pull=never', '--network=none', '--user=1000:1000',
        '--mount', f'type=bind,source={ROOT},target=/repo,readonly',
        '--mount', f'type=bind,source={bridge},target=/bridge,readonly',
        '--tmpfs=/tmp:rw,exec', '--workdir', '/repo', args.image,
        'sh', '-c', CONTAINER_SCRIPT,
    ]
    result = subprocess.run(command, text=True, capture_output=True)
    sys.stdout.write(result.stdout)
    sys.stderr.write(result.stderr)
    observed = {}
    for line in result.stdout.splitlines():
        parts = line.split()
        if len(parts) == 3 and parts[0] == 'MODE' and parts[2].startswith('rc='):
            observed[parts[1]] = int(parts[2][3:])
    for mode, _tool, _gate, expected in MODES:
        got = observed.get(mode)
        if got != expected:
            print(f'FAIL lifecycle fixture mode {mode}: expected {expected}, got {got}',
                  file=sys.stderr)
            return 1
    print('PASS installed DicUT public GTK2 lifecycle bridge '
          '(main returns before any destroy; modal/startup resume; PropertyAux/opt-out untouched)')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
