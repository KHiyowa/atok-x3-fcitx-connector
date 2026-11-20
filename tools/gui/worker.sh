#!/bin/sh
# Trusted controller; no GUI socket, bus, host home or product write access.
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR}"
[ "$#" = 1 ] || { echo 'Usage: sh tools/gui/worker.sh /tmp/opencode/atok-gui-XXXXXXXX' >&2; exit 1; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
[ ! -L "$1" ] || { echo 'Trial session must not be a symlink' >&2; exit 1; }
session=$(CDPATH= cd -- "$1" && pwd)
session_parent=${session%/*}
session_name=${session##*/}
[ "$session_parent" = /tmp/opencode ] || { echo 'Trial session must be a direct child of /tmp/opencode' >&2; exit 1; }
case "$session_name" in
    atok-gui-????????)
        session_suffix=${session_name#atok-gui-}
        case "$session_suffix" in *[!A-Za-z0-9]*) echo 'Unsafe trial session name' >&2; exit 1 ;; esac ;;
    *) echo 'Unexpected trial session name' >&2; exit 1 ;;
esac
[ "$(stat -c %u "$session")" = "$(id -u)" ] &&
    [ $((0$(stat -c %a "$session") & 0077)) -eq 0 ] || {
        echo 'Trial session owner or permissions are unsafe' >&2; exit 1;
    }
ipc="$session/ipc"
[ -d "$ipc" ] && [ ! -L "$ipc" ] &&
    [ "$(stat -c %u "$ipc")" = "$(id -u)" ] &&
    [ $((0$(stat -c %a "$ipc") & 0077)) -eq 0 ] || {
        echo 'Trial IPC directory owner or permissions are unsafe' >&2; exit 1;
    }
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
runtime=$(CDPATH= cd -- "${ATOK_RUNTIME_DIR:-$external/connector-runtime}" && pwd)
worker_build=${ATOK_WORKER_BUILD_DIR:-$root/build/worker}
case "$worker_build" in /*) ;; *) worker_build="$root/$worker_build" ;; esac
docker_command=${ATOK_DOCKER_BIN:-docker}
docker_bin=$(command -v "$docker_command") || {
    echo 'Docker CLI is missing or not resolvable through PATH' >&2; exit 1;
}
[ -x "$docker_bin" ] || { echo 'Docker CLI is not executable' >&2; exit 1; }
[ -d "$worker_build" ] && [ ! -L "$worker_build" ] &&
    [ -f "$worker_build/atok-worker" ] || {
        echo 'Worker build directory is missing or unsafe' >&2; exit 1;
    }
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
controller_name=
if [ -n "${ATOK_GUI_WORKER_CONTROLLER_NAME:-}" ]; then
    case "$ATOK_GUI_WORKER_CONTROLLER_NAME" in
        atok-gui-controller-*) controller_suffix=${ATOK_GUI_WORKER_CONTROLLER_NAME#atok-gui-controller-} ;;
        *) echo 'Unsafe controller container name' >&2; exit 1 ;;
    esac
    [ "${#controller_suffix}" -eq 16 ] || { echo 'Unsafe controller container name' >&2; exit 1; }
    case "$controller_suffix" in *[!a-f0-9]*) echo 'Unsafe controller container name' >&2; exit 1 ;; esac
    controller_name="--name=$ATOK_GUI_WORKER_CONTROLLER_NAME"
fi
worker_name=
if [ -n "${ATOK_GUI_WORKER_CONTAINER_NAME:-}" ]; then
    case "$ATOK_GUI_WORKER_CONTAINER_NAME" in
        atok-gui-worker-*) worker_suffix=${ATOK_GUI_WORKER_CONTAINER_NAME#atok-gui-worker-} ;;
        *) echo 'Unsafe worker container name' >&2; exit 1 ;;
    esac
    [ "${#worker_suffix}" -eq 16 ] || { echo 'Unsafe worker container name' >&2; exit 1; }
    case "$worker_suffix" in *[!a-f0-9]*) echo 'Unsafe worker container name' >&2; exit 1 ;; esac
    worker_name="--env=ATOK_GUI_WORKER_CONTAINER_NAME=$ATOK_GUI_WORKER_CONTAINER_NAME"
fi
if [ -n "$controller_name" ] && [ -n "$worker_name" ] &&
   [ "$controller_suffix" != "$worker_suffix" ]; then
    echo 'Controller and worker names must share the same session nonce' >&2
    exit 1
fi
exec "$docker_bin" run --rm --init --pull=never --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
    --group-add="$(stat -c %g /var/run/docker.sock)" \
    $controller_name \
    --tmpfs=/tmp/opencode:rw,nosuid,nodev,size=32m \
    --mount type=bind,source=/var/run/docker.sock,target=/var/run/docker.sock \
    --mount "type=bind,source=$root,target=$root,readonly" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount "type=bind,source=$runtime,target=$runtime,readonly" \
    --mount "type=bind,source=$session,target=$session" \
    --mount "type=bind,source=$worker_build,target=$worker_build,readonly" \
    --env "HOME=$session/home" \
    --env "ATOK_EXTERNAL_DIR=$external" --env "ATOK_RUNTIME_DIR=$runtime" \
    --env "ATOK_WORKER_BUILD_DIR=$worker_build" \
    --env "ATOK_TEST_IMAGE=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    --env "ATOK_PROPERTYAUX_RUNTIME_IMAGE=${ATOK_PROPERTYAUX_RUNTIME_IMAGE:-}" \
    $save_optin $native_optin $dicut_optin $diag_optin $worker_name \
    --env ATOK_TEST_CONTAINER_LIBS=1 --env PYTHONDONTWRITEBYTECODE=1 \
    --workdir "$root" "${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    python3 tools/gui/worker.py "$session"
