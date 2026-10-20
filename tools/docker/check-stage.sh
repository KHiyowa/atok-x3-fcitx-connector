#!/bin/sh
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR to the external product tree}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
docker run --rm --pull=never --network=none --read-only \
    --cap-drop=ALL --security-opt=no-new-privileges \
    --user="$(id -u):$(id -g)" \
    --tmpfs="/tmp/opencode:rw,nosuid,nodev,size=512m,uid=$(id -u),gid=$(id -g)" \
    --mount "type=bind,source=$root,target=/work,readonly" \
    --mount "type=bind,source=$external,target=/external,readonly" \
    --workdir /work --env ATOK_EXTERNAL_DIR=/external --env PYTHONDONTWRITEBYTECODE=1 \
    atok-x3-test:bookworm python3 tests/package/check_stage.py
