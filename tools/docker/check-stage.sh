#!/bin/sh
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR to the external product tree}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
host_version=$(sed -n 's/^VERSION_ID=//p' /etc/os-release 2>/dev/null | head -n 1 | tr -d '"')
case "$host_version" in
    26.10|26.10.*) default_image=atok-x3-test:2610 ;;
    *) default_image=atok-x3-test:2604 ;;
esac
image=${ATOK_TEST_IMAGE:-$default_image}
docker run --rm --pull=never --network=none --read-only \
    --cap-drop=ALL --security-opt=no-new-privileges \
    --user="$(id -u):$(id -g)" \
    --tmpfs="/tmp/opencode:rw,nosuid,nodev,size=512m,uid=$(id -u),gid=$(id -g)" \
    --mount "type=bind,source=$root,target=/work,readonly" \
    --mount "type=bind,source=$external,target=/external,readonly" \
    --workdir /work --env ATOK_EXTERNAL_DIR=/external --env PYTHONDONTWRITEBYTECODE=1 \
    "$image" python3 tests/package/check_stage.py
