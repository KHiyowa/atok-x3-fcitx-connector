#!/bin/sh
# Synthetic-only installer/stage checks; never mounts product assets or system paths.
set -eu
exec "$(dirname -- "$0")/check-installer-tests.sh"
