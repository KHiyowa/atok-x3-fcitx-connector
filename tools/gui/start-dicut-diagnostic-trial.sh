#!/bin/sh
# Explicit opt-in startup diagnostics on the existing isolated DicUT trial path.
set -eu
[ "$#" -eq 0 ] || { echo 'Usage: sh tools/gui/start-dicut-diagnostic-trial.sh' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
export ATOK_DICUT_TRACE_STARTUP=1
export ATOK_IPC_DIAG=1
export ATOK_FCITX_TRACE_LIFECYCLE=1
exec sh "$root/tools/gui/start-dicut-screen-trial.sh"
