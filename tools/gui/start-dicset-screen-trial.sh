#!/bin/sh
# User-run launcher for the immutable dictionary-set Get compatibility stage.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
ATOK_KANA_SCREEN_STAGE=${ATOK_KANA_SCREEN_STAGE:-$root/build/input-method-only-ready-20261015-02}
export ATOK_KANA_SCREEN_STAGE
exec sh "$root/tools/gui/start-kana-screen-trial.sh" "$@"
