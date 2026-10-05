#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
image=${ATOK_FCITX_TEST_IMAGE:-atok-x3-fcitx5:resolute}
docker build -t "$image" "$root/tools/docker/fcitx5"
# No product assets, Docker socket, host home, GUI sockets or session bus.
docker run --rm --init --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --ulimit=core=0 --user="$(id -u):$(id -g)" \
    --mount "type=bind,source=$root,target=/work" --workdir /work \
    --env PYTHONDONTWRITEBYTECODE=1 --env HOME=/tmp/atok-test-home "$image" \
    bash -o pipefail -c 'set -eu; mkdir -p build/fcitx5 /tmp/opencode "$HOME"; sh tools/docker/run-fcitx5.sh 2>&1 | tee build/fcitx5/check.log'
