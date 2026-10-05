#!/bin/sh
# Controller tests only: no actual GUI session or real home is mounted.
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
mkdir -p /tmp/opencode
docker run --rm --init --pull=never --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
    --group-add="$(stat -c %g /var/run/docker.sock)" \
    --mount type=bind,source=/var/run/docker.sock,target=/var/run/docker.sock \
    --mount "type=bind,source=$root,target=$root,readonly" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount type=bind,source=/tmp/opencode,target=/tmp/opencode \
    --env "ATOK_EXTERNAL_DIR=$external" \
    --env "ATOK_RUNTIME_DIR=${ATOK_RUNTIME_DIR:-$external/connector-runtime}" \
    --env "ATOK_TEST_IMAGE=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    --env ATOK_TEST_CONTAINER_LIBS=1 --env PYTHONDONTWRITEBYTECODE=1 \
    --workdir "$root" "${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    python3 tests/fcitx5/check_gui_trial.py
