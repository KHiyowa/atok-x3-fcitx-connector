#!/bin/sh
# User-run launcher for the immutable kana-save screen-test stage.
set -eu
[ "$#" -eq 0 ] || { echo 'Usage: sh tools/gui/start-kana-screen-trial.sh' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
stage=${ATOK_KANA_SCREEN_STAGE:-$root/build/input-method-only-ready-20261015-02}
for artifact in fcitx5/atokx3.so worker/atok-worker \
                propertyaux/propertyaux-launcher propertyaux/libiiimcf.so.3 \
                propertyaux/libiiimp.so.1; do
    [ -f "$stage/$artifact" ] || { echo "Missing staged artifact: $stage/$artifact" >&2; exit 1; }
done
manifest=$stage/SHA256SUMS
[ -f "$manifest" ] || { echo "Missing stage manifest: $manifest" >&2; exit 1; }
(
    cd -- "$stage"
    sha256sum --check --strict SHA256SUMS
) || { echo "Stage SHA256 verification failed: $stage" >&2; exit 1; }
if pgrep -u "$(id -u)" -x fcitx5 >/dev/null; then
    echo 'Fcitx5 is already running. Refusing to touch the host daemon.' >&2; exit 1
fi
export ATOK_FCITX_BUILD_DIR="$stage/fcitx5"
export ATOK_WORKER_BUILD_DIR="$stage/worker"
export ATOK_PROPERTYAUX_BUILD_DIR="$stage/propertyaux"
export ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1
export ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1
export ATOK_IPC_DIAG=1
echo 'PropertyAux trial policy: only the ATOK input method may be saved; every other changed property is discarded.' >&2
exec sh "$root/tools/gui/start-trial.sh"
