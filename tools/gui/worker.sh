#!/bin/sh
# Trusted controller; no GUI socket, bus, host home or product write access.
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR}"
[ "$#" = 1 ] || { echo 'Usage: sh tools/gui/worker.sh /tmp/opencode/atok-gui-XXXXXXXX' >&2; exit 1; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
runtime=$(CDPATH= cd -- "${ATOK_RUNTIME_DIR:-$external/connector-runtime}" && pwd)
worker_build=${ATOK_WORKER_BUILD_DIR:-$root/build/worker}
save_optin=
native_optin=
if [ "${ATOK_DICUT_ALLOW_INITIAL_VIEW:-}" != 1 ]; then
    [ "${ATOK_PROPERTYAUX_ALLOW_KANA_SAVE:-}" = 1 ] && save_optin=--env=ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1 || :
    [ "${ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE:-}" = 1 ] && native_optin=--env=ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1 || :
fi
dicut_optin=
[ "${ATOK_DICUT_ALLOW_INITIAL_VIEW:-}" = 1 ] && dicut_optin=--env=ATOK_DICUT_ALLOW_INITIAL_VIEW=1
diag_optin=
[ "${ATOK_IPC_DIAG:-}" = 1 ] && diag_optin=--env=ATOK_IPC_DIAG=1
exec docker run --rm --init --pull=never --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
    --group-add="$(stat -c %g /var/run/docker.sock)" \
    --mount type=bind,source=/var/run/docker.sock,target=/var/run/docker.sock \
    --mount "type=bind,source=$root,target=$root,readonly" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount "type=bind,source=$runtime,target=$runtime,readonly" \
    --mount type=bind,source=/tmp/opencode,target=/tmp/opencode \
    --env "ATOK_EXTERNAL_DIR=$external" --env "ATOK_RUNTIME_DIR=$runtime" \
    --env "ATOK_WORKER_BUILD_DIR=$worker_build" \
    --env "ATOK_TEST_IMAGE=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    --env "ATOK_PROPERTYAUX_RUNTIME_IMAGE=${ATOK_PROPERTYAUX_RUNTIME_IMAGE:-}" \
    $save_optin $native_optin $dicut_optin $diag_optin \
    --env ATOK_TEST_CONTAINER_LIBS=1 --env PYTHONDONTWRITEBYTECODE=1 \
    --workdir "$root" "${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    python3 tools/gui/worker.py "$1"
