#!/bin/sh
# Deliberately disabled: safe parallel display isolation is not yet implemented.
set -eu
echo 'UNSUPPORTED: private GUI trial is disabled. It cannot prove display/bus isolation from an existing Fcitx session; no process, display, home, or trial directory was accessed.' >&2
exit 1
