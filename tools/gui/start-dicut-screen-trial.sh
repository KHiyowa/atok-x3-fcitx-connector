#!/bin/sh
# Explicit initial-view-only DicUT trial using a fresh Fcitx trial and immutable stage.
set -eu
[ "$#" -eq 0 ] || { echo 'Usage: sh tools/gui/start-dicut-screen-trial.sh' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
stage=${ATOK_DICUT_STAGE:-$root/build/dicut-xim-check-ready-20261015-01}
[ ! -L "$stage" ] || { echo "Stage path must not be a symlink: $stage" >&2; exit 1; }
for artifact in fcitx5/atokx3.so worker/atok-worker propertyaux/propertyaux-launcher \
                propertyaux/libiiimcf.so.3 propertyaux/libiiimp.so.1; do
    [ -f "$stage/$artifact" ] || { echo "Missing staged artifact: $stage/$artifact" >&2; exit 1; }
done
[ -f "$stage/SHA256SUMS" ] || { echo "Missing stage manifest: $stage/SHA256SUMS" >&2; exit 1; }
(cd -- "$stage" && sha256sum --check --strict SHA256SUMS) || {
    echo "Stage SHA256 verification failed: $stage" >&2; exit 1;
}
if pgrep -u "$(id -u)" -x fcitx5 >/dev/null; then
    echo 'Fcitx5 is already running. Refusing to touch the host daemon.' >&2; exit 1
fi
export ATOK_FCITX_BUILD_DIR="$stage/fcitx5"
export ATOK_WORKER_BUILD_DIR="$stage/worker"
export ATOK_PROPERTYAUX_BUILD_DIR="$stage/propertyaux"
export ATOK_DICUT_STAGE="$stage"
export ATOK_DICUT_ALLOW_INITIAL_VIEW=1
export ATOK_IPC_DIAG=1
unset ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE ATOK_PROPERTYAUX_ALLOW_KANA_SAVE ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY
echo 'Initial display is verified; editing is unverified. Real home/existing dictionaries are not connected; writes may affect the disposable store.' >&2
exec sh "$root/tools/gui/start-trial.sh"
