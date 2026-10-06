#!/bin/sh
# Manual entry point: prepare verified settings automatically, then start a fresh trial.
set -eu
[ "$#" -le 1 ] || { echo 'Usage: sh tools/gui/start-settings-trial.sh [--prepare-only]' >&2; exit 2; }
mode=${1:-}
[ -z "$mode" ] || [ "$mode" = --prepare-only ] || { echo 'Unknown option' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
# This workspace keeps external assets beside the repository. Never copy them in.
external=${ATOK_EXTERNAL_DIR:-$root/../investigation}
[ -d "$external" ] || { echo 'Set ATOK_EXTERNAL_DIR to your external investigation tree' >&2; exit 1; }
export ATOK_EXTERNAL_DIR=$(CDPATH= cd -- "$external" && pwd)
if [ -z "$mode" ]; then
    if pgrep -u "$(id -u)" -x fcitx5 >/dev/null; then
        echo 'Fcitx5 is running. Stop it manually per docs/gui-trial.md; no daemon was changed.' >&2
        echo 'To prepare without stopping Fcitx5: sh tools/gui/start-settings-trial.sh --prepare-only' >&2
        exit 1
    fi
    python=${ATOK_SETTINGS_PYTHON:-/usr/bin/python3}
    case "$python" in /*) ;; *) echo 'ATOK_SETTINGS_PYTHON must be absolute' >&2; exit 1 ;; esac
    "$python" -c 'from PyQt6.QtWidgets import QApplication' || {
        echo 'PyQt6 is required for the settings window. No package was installed.' >&2; exit 1;
    }
fi
if ! settings=$(python3 "$root/tools/settings/trial_assets.py" resolve "$ATOK_EXTERNAL_DIR") ||
        [ ! -f "$root/build/worker/atok-worker" ] || [ ! -f "$root/build/fcitx5/atokx3.so" ]; then
    echo 'Preparing and checking schema/policy in Docker (no GUI or normal Fcitx changes)...'
    sh "$root/tools/docker/check-settings.sh"
    settings=$(python3 "$root/tools/settings/trial_assets.py" resolve "$ATOK_EXTERNAL_DIR")
fi
export ATOK_SETTINGS_SCHEMA="$settings/schema.json"
export ATOK_SETTINGS_POLICY="$settings/policy.bin"
printf 'Verified schema: %s\nVerified policy: %s\n' "$ATOK_SETTINGS_SCHEMA" "$ATOK_SETTINGS_POLICY"
if [ "$mode" = --prepare-only ]; then
    echo 'Prepared. After the manual stop/recovery preparations, run: sh tools/gui/start-settings-trial.sh'
    exit 0
fi
exec sh "$root/tools/gui/start-trial.sh"
