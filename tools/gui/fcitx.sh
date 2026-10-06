#!/bin/sh
# Manual foreground launch only: never replace/stop an existing daemon.
set -eu
[ "$#" = 1 ] || { echo 'Usage: sh tools/gui/fcitx.sh TRIAL_DIRECTORY' >&2; exit 1; }
session=$(CDPATH= cd -- "$1" && pwd)
case "$session" in /tmp/opencode/atok-gui-*) ;; *) echo 'Not a trial directory' >&2; exit 1 ;; esac
[ -S "$session/ipc/worker.sock" ] || { echo 'Start worker and wait for READY first' >&2; exit 1; }
[ -f "$session/config/profile" ] && [ -f "$session/addon/atokx3.so" ]
inline_preedit=${ATOK_FCITX_INLINE_PREEDIT:-0}
case "$inline_preedit" in
    0|1) ;;
    *) echo 'ATOK_FCITX_INLINE_PREEDIT must be 0 or 1' >&2; exit 1 ;;
esac
if pgrep -u "$(id -u)" -x fcitx5 >/dev/null; then
    echo 'An Fcitx5 daemon is still running. Follow the manual stop/recovery instructions; no replacement performed.' >&2
    exit 1
fi
# Set only for this process. Keep system addon/data search paths available.
export FCITX_CONFIG_HOME="$session/config"
export FCITX_DATA_HOME="$session/data"
# FCITX_ADDON_DIRS overrides the compiled-in addon library search path. Preserve
# packaged system addons (DBus frontend, UI, Wayland/XCB, etc.) as well as ours.
system_addons=
for directory in /usr/lib/*/fcitx5 /usr/lib/fcitx5; do
    [ -d "$directory" ] || continue
    system_addons=${system_addons:+$system_addons:}$directory
done
[ -n "$system_addons" ] || { echo 'Cannot locate packaged Fcitx5 addon libraries under /usr/lib' >&2; exit 1; }
export FCITX_ADDON_DIRS="$session/addon:$system_addons${FCITX_ADDON_DIRS:+:$FCITX_ADDON_DIRS}"
export ATOK_FCITX_ALLOW_ISOLATED=1 ATOK_FCITX_SOCKET="$session/ipc/worker.sock"
export ATOK_FCITX_INLINE_PREEDIT="$inline_preedit"
printf 'ATOK inline client preedit: %s\n' "$inline_preedit"
# Settings are opt-in and use only the addon-owned management endpoint.
if [ -n "${ATOK_SETTINGS_SCHEMA:-}" ]; then
    root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
    case "$ATOK_SETTINGS_SCHEMA" in /*) ;; *) echo 'ATOK_SETTINGS_SCHEMA must be absolute' >&2; exit 1 ;; esac
    [ -r "$ATOK_SETTINGS_SCHEMA" ] || { echo 'Cannot read ATOK_SETTINGS_SCHEMA' >&2; exit 1; }
    export ATOK_FCITX_SETTINGS_SOCKET="$session/ipc/settings.sock"
    export ATOK_FCITX_SETTINGS_LAUNCHER="$root/tools/settings/launch_fcitx.py"
fi
set -C
exec fcitx5 > "$session/fcitx.log" 2>&1
