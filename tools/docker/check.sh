#!/bin/sh
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR to the external investigation tree}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
runtime=${ATOK_RUNTIME_DIR:-"$external/connector-runtime"}
# Default the development image to the host Ubuntu release, matching the
# installer's 32-bit worker/build image selection. ATOK_TEST_BASE_IMAGE keeps
# the build base overridable separately from the image tag.
host_version=$(sed -n 's/^VERSION_ID=//p' /etc/os-release 2>/dev/null | head -n 1 | tr -d '"')
case "$host_version" in
    26.10|26.10.*)
        default_image=atok-x3-test:2610
        default_base_image=ubuntu:26.10
        ;;
    *)
        default_image=atok-x3-test:2604
        default_base_image=ubuntu:26.04
        ;;
esac
image=${ATOK_TEST_IMAGE:-$default_image}
base_image=${ATOK_TEST_BASE_IMAGE:-$default_base_image}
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
docker build --build-arg "BASE_IMAGE=$base_image" -t "$image" "$root/tools/docker"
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
