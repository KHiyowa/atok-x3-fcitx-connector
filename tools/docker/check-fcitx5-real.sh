#!/bin/sh
set -eu
case "${1:-}" in
    ''|--reset|--homonym-cases) [ "$#" -le 1 ] || { echo 'Usage: check-fcitx5-real.sh [--reset|--homonym-cases|--homonym-group READING CANDIDATE]' >&2; exit 2; } ;;
    --homonym-group) [ "$#" = 3 ] || { echo 'Usage: check-fcitx5-real.sh --homonym-group READING CANDIDATE' >&2; exit 2; } ;;
    *) echo 'Usage: check-fcitx5-real.sh [--reset|--homonym-cases|--homonym-group READING CANDIDATE]' >&2; exit 2 ;;
esac
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR; run CLI regression and check-fcitx5.sh first}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
runtime=$(CDPATH= cd -- "${ATOK_RUNTIME_DIR:-$external/connector-runtime}" && pwd)
case "$runtime/" in
    "$root/"*|"$external/root/"*|"$external/update/"*)
        echo "Runtime overlaps repository or original product tree" >&2; exit 1 ;;
esac
[ "$(id -u)" = 1000 ] || { echo "Existing IPC fixtures require UID 1000" >&2; exit 1; }
mkdir -p /tmp/opencode
# Trusted controller only. Neither real worker nor Fcitx test client receives this socket.
docker run --rm --init --pull=never --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
    --group-add="$(stat -c %g /var/run/docker.sock)" \
    --mount "type=bind,source=/var/run/docker.sock,target=/var/run/docker.sock" \
    --mount "type=bind,source=$root,target=$root" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount "type=bind,source=/tmp/opencode,target=/tmp/opencode" \
    --env "ATOK_EXTERNAL_DIR=$external" --env "ATOK_RUNTIME_DIR=$runtime" \
    --env "ATOK_TEST_IMAGE=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    --env "ATOK_REAL_WORKER_OUT_DIR=${ATOK_REAL_WORKER_OUT_DIR:-}" \
    --env ATOK_TEST_CONTAINER_LIBS=1 --env PYTHONDONTWRITEBYTECODE=1 \
    --env "ATOK_FCITX_TEST_IMAGE=${ATOK_FCITX_TEST_IMAGE:-atok-x3-fcitx5:resolute}" \
    --workdir "$root" "${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    python3 tests/fcitx5/check_real_worker.py "$@"
