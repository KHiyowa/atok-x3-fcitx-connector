#!/usr/bin/env python3
"""Public GTK2 lifecycle contract for the DicUT-only preload bridge.

Compiles ``tests/probe/test_dicut_close_lifecycle.c`` inside the isolated 32-bit
GTK2 image and runs every mode against an already-built bridge.  The fixture is
a synthetic GTK2 application: it emits the real public ``delete-event`` signal.
Button cases use an explicitly mocked worker peer and the shim's public IIIMCF
API to forward the known index-5 Close SET after a direct hide. These mock
acknowledgements test lifecycle scope, not genuine product behavior or success.

  * ``main``        : the bridge must let ``gtk_main`` return *without* destroying
                      the widget tree, so the application's own post-main cleanup
                      performs the destroy (a hide-only exit, or a premature
                      destroy during the loop, is a fail).
  * ``late-main``   : the same as ``main`` but the window is first shown from
                      *inside* the loop, after ``gtk_main`` has already been
                      entered (the real VM ordering); a bridge that only looks at
                      startup visibility can never arm here.
  * ``late-modal``  : a transient dialog closed from inside the loop must not
                      finish the main window.
  * ``other-visible``: the main window's delete while another toplevel is still
                      visible must not quit.
  * ``nested``      : a delete seen inside a nested ``gtk_main`` must not finish
                      the outer loop.
  * ``nested-unwind``: the product itself quits its nested loop from the delete
                      handler and returns to the outer loop before the bridge's
                      idle can run; the bridge must not then mistake the outer
                      level for a genuine close.
  * ``reenter``     : the product's own delete handler quits the first outer loop
                      with the window still hidden and then enters a second
                      ``gtk_main``; a close observation queued from the returned
                      loop must never finish the new, unrelated loop.
  * ``nested-then-reenter``: a nested loop runs and returns first, then the still
                      active outer loop sees the delete and quits; the pending
                      observation must belong to/restored for the outer loop (not
                      the returned nested id) so the following loop is untouched.
  * ``refuse-close``: a delete handler that declines to hide the window must not
                      quit.
  * ``popup``       : a popup window's delete must never finish the main loop.
  * ``modal``       : a transient dialog close must never finish the main window.
  * ``startup``     : hiding/re-showing the main window at startup must not quit.
  * ``propertyaux`` : ATOK_AUX_TOOL=PropertyAux must never install the bridge.
  * ``optout``      : ATOK_DICUT_EXIT_ON_CLOSE=0 must never install the bridge.
  * ``button-*``    : direct button hide followed by the exact accepted Close
                      SET, including async reply-style hide, nested/reentrant
                      guards and tool/opt-in isolation.
  * ``button-unnotified-*``: hide without Close SET must never finish the loop.
  * ``button-rejected-main`` / ``button-wrong-close-main`` /
    ``button-create-only-main``: a rejected SET, different command or event
                      construction without forwarding must never authorize exit.

``main``/``late-main`` must also emit the concise ``dicut_close_bridge_quit_main``
lifecycle diagnostic on stderr *without* ATOK_IPC_DIAG: the installed launcher
does not set it, and a silent arm/quit failure is what hid the earlier VM lock
leak.  No other IPC tracing is required or enabled by default.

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
    ('late-main', 'DicUTAux', '1', 0),
    ('late-modal', 'DicUTAux', '1', 0),
    ('other-visible', 'DicUTAux', '1', 0),
    ('other-visible-then-hide', 'DicUTAux', '1', 0),
    ('nested', 'DicUTAux', '1', 0),
    ('nested-unwind', 'DicUTAux', '1', 0),
    ('reenter', 'DicUTAux', '1', 0),
    ('nested-then-reenter', 'DicUTAux', '1', 0),
    ('refuse-close', 'DicUTAux', '1', 0),
    ('refuse-then-hide', 'DicUTAux', '1', 0),
    ('popup', 'DicUTAux', '1', 0),
    ('modal', 'DicUTAux', '1', 0),
    ('startup', 'DicUTAux', '1', 0),
    ('propertyaux', 'PropertyAux', '1', 0),
    ('optout', 'DicUTAux', '0', 0),
    ('button-main', 'DicUTAux', '1', 0),
    ('button-late-main', 'DicUTAux', '1', 0),
    ('button-async-main', 'DicUTAux', '1', 0),
    ('button-async-late-main', 'DicUTAux', '1', 0),
    ('button-async-nested', 'DicUTAux', '1', 0),
    ('button-unnotified-main', 'DicUTAux', '1', 0),
    ('button-unnotified-async-main', 'DicUTAux', '1', 0),
    ('button-rejected-main', 'DicUTAux', '1', 0),
    ('button-wrong-close-main', 'DicUTAux', '1', 0),
    ('button-create-only-main', 'DicUTAux', '1', 0),
    ('button-unnotified-reenter', 'DicUTAux', '1', 0),
    ('button-wrong-token-main', 'DicUTAux', '1', 0),
    ('button-with-string-main', 'DicUTAux', '1', 0),
    ('button-destroy-in-hide-main', 'DicUTAux', '1', 0),
    ('button-modal', 'DicUTAux', '1', 0),
    ('button-popup', 'DicUTAux', '1', 0),
    ('button-other-visible', 'DicUTAux', '1', 0),
    ('button-nested', 'DicUTAux', '1', 0),
    ('button-nested-unwind', 'DicUTAux', '1', 0),
    ('button-reenter', 'DicUTAux', '1', 0),
    ('button-nested-then-reenter', 'DicUTAux', '1', 0),
    ('button-propertyaux', 'PropertyAux', '1', 0),
    ('button-optout', 'DicUTAux', '0', 0),
)

CONTAINER_SCRIPT = r'''
set -eu
export PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig
gcc -m32 -std=c11 -Wno-deprecated-declarations /repo/tests/probe/test_dicut_close_lifecycle.c \
    $(pkg-config --cflags --libs gtk+-2.0) -ldl -o /tmp/close-fixture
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
    cat "/tmp/fixture-$name.err"
    if grep -E 'Gtk-CRITICAL|GLib-GObject-CRITICAL|invalid unclassed pointer' "/tmp/fixture-$name.err"; then
        printf 'ERROR lifecycle GTK warning in %s\n' "$name"
    fi
    case "$name" in
        main|late-main|button-main|button-late-main|button-async-main|button-async-late-main)
            if ! grep -q 'PAUX_BRIDGE event=dicut_close_bridge_quit_main' "/tmp/fixture-$name.err"; then
                printf 'ERROR lifecycle default diagnostics missing in %s\n' "$name"
            fi
            ;;
    esac
}
run_mode main DicUTAux 1
run_mode late-main DicUTAux 1
run_mode late-modal DicUTAux 1
run_mode other-visible DicUTAux 1
run_mode other-visible-then-hide DicUTAux 1
run_mode nested DicUTAux 1
run_mode nested-unwind DicUTAux 1
run_mode reenter DicUTAux 1
run_mode nested-then-reenter DicUTAux 1
run_mode refuse-close DicUTAux 1
run_mode refuse-then-hide DicUTAux 1
run_mode popup DicUTAux 1
run_mode modal DicUTAux 1
run_mode startup DicUTAux 1
run_mode propertyaux PropertyAux 1
run_mode optout DicUTAux 0
run_mode button-main DicUTAux 1
run_mode button-late-main DicUTAux 1
run_mode button-async-main DicUTAux 1
run_mode button-async-late-main DicUTAux 1
run_mode button-async-nested DicUTAux 1
run_mode button-unnotified-main DicUTAux 1
run_mode button-unnotified-async-main DicUTAux 1
run_mode button-rejected-main DicUTAux 1
run_mode button-wrong-close-main DicUTAux 1
run_mode button-create-only-main DicUTAux 1
run_mode button-unnotified-reenter DicUTAux 1
run_mode button-wrong-token-main DicUTAux 1
run_mode button-with-string-main DicUTAux 1
run_mode button-destroy-in-hide-main DicUTAux 1
run_mode button-modal DicUTAux 1
run_mode button-popup DicUTAux 1
run_mode button-other-visible DicUTAux 1
run_mode button-nested DicUTAux 1
run_mode button-nested-unwind DicUTAux 1
run_mode button-reenter DicUTAux 1
run_mode button-nested-then-reenter DicUTAux 1
run_mode button-propertyaux PropertyAux 1
run_mode button-optout DicUTAux 0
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
    if result.returncode or 'ERROR lifecycle' in result.stdout:
        print('FAIL lifecycle execution or diagnostics', file=sys.stderr)
        return 1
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
