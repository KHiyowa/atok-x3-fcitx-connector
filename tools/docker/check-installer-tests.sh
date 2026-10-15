#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
image=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}
docker run --rm --pull=never --network=none --read-only --cap-drop=ALL \
    --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
    --tmpfs=/tmp:rw,nosuid,nodev,uid=1000,gid=1000 \
    --mount "type=bind,source=$root,target=/work,readonly" --workdir /work "$image" \
    sh -c 'mkdir -p /tmp/opencode; python3 tests/unit/test_installer_main_port.py; python3 tests/package/check_install.py'
