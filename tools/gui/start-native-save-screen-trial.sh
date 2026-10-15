#!/bin/sh
# Explicit opt-in native PropertyAux save in a fresh isolated trial only.
set -eu
[ "$#" -eq 0 ] || { echo 'Usage: sh tools/gui/start-native-save-screen-trial.sh' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
stage=${ATOK_NATIVE_SAVE_STAGE:-$root/build/native-save-ready-20261015-03}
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
export ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1
unset ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY
unset ATOK_PROPERTYAUX_ALLOW_KANA_SAVE
export ATOK_IPC_DIAG=1
echo 'Native PropertyAux save is forwarded without setting-value filtering; fresh isolated store only. Behavior is not fully verified and no real user data is connected.' >&2
exec sh "$root/tools/gui/start-trial.sh"
