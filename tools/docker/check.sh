#!/bin/sh
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR to the external investigation tree}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
runtime=${ATOK_RUNTIME_DIR:-"$external/connector-runtime"}
image=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}
echo "NOTE: this standard check does not run CMake/CTest. Run ATOK_EXTERNAL_DIR=\"$external\" sh tools/docker/check-fcitx5.sh separately for the Debug and ASan/UBSan CTest suites, including IIIMF-dependent adapter/host tests." >&2
case "$runtime/" in
    "$root/"*|"$external/root/"*|"$external/update/"*)
        echo "Runtime must be outside repository and original product trees" >&2; exit 1 ;;
esac
mkdir -p "$runtime" /tmp/opencode
runtime=$(CDPATH= cd -- "$runtime" && pwd)
case "$runtime/" in
    "$root/"*|"$external/root/"*|"$external/update/"*)
        echo "Resolved runtime overlaps repository or original product trees" >&2; exit 1 ;;
esac
if [ "$(id -u)" != 1000 ]; then
    echo "Existing IPC fixtures require UID 1000" >&2; exit 1
fi
docker build -t "$image" "$root/tools/docker"
# This trusted controller uses the host daemon; it is not a security sandbox.
# Keep paths identical so child containers can bind-mount them via that daemon.
docker run --rm --init --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --ulimit=core=0 --user="$(id -u):$(id -g)" \
    --group-add="$(stat -c %g /var/run/docker.sock)" \
    --mount "type=bind,source=/var/run/docker.sock,target=/var/run/docker.sock" \
    --mount "type=bind,source=$root,target=$root" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount "type=bind,source=$runtime,target=$runtime" \
    --mount "type=bind,source=/tmp/opencode,target=/tmp/opencode" \
    --tmpfs /usr/lib/fcitx5:rw,nosuid,nodev,size=1m,uid=1000,gid=1000,mode=0700 \
    --env "ATOK_EXTERNAL_DIR=$external" --env "ATOK_RUNTIME_DIR=$runtime" \
    --env "IIIMF_SOURCE_DIR=$external/source/trunk" \
    --env "ATOK_TEST_IMAGE=$image" --env ATOK_TEST_CONTAINER_LIBS=1 \
    --env PYTHONDONTWRITEBYTECODE=1 --workdir "$root" "$image" \
    bash -o pipefail -c 'set -eu; mkdir -p build/docker; { date -u; gcc --version; python3 --version; make test probe worker check-ipc check-probe; python3 tools/audit_repository.py --working-tree; } 2>&1 | tee build/docker/check.log'
