#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=
if [ -n "${ATOK_EXTERNAL_DIR:-}" ]; then
    external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
    iiimf_source="$external/source/trunk"
    if [ ! -f "$iiimf_source/include/iiimcf.h" ]; then
        echo "IIIMF source missing: $iiimf_source/include/iiimcf.h" >&2; exit 1
    fi
else
    echo "IIIMF_SOURCE_DIR is unset; IIIMF-dependent adapter/host CTests will be explicitly skipped" >&2
fi
host_version=$(sed -n 's/^VERSION_ID=//p' /etc/os-release 2>/dev/null | head -n 1 | tr -d '"')
case "$host_version" in
    26.10|26.10.*)
        default_image=atok-x3-fcitx5:2610
        default_base_image=ubuntu:26.10
        ;;
    *)
        default_image=atok-x3-fcitx5:resolute
        default_base_image=ubuntu:26.04
        ;;
esac
image=${ATOK_FCITX_TEST_IMAGE:-$default_image}
base_image=${ATOK_FCITX_TEST_BASE_IMAGE:-$default_base_image}
docker build --build-arg "BASE_IMAGE=$base_image" -t "$image" "$root/tools/docker/fcitx5"
mkdir -p "$root/build/fcitx5"
run_id=$(date -u +%Y%m%dT%H%M%SZ)-$$
run_dir="$root/../.fcitx5-run-$run_id"
mkdir -p "$run_dir"
chmod 755 "$run_dir"
trap 'rm -rf -- "$run_dir"' EXIT
mkdir -p "$root/build/fcitx5/runner-$run_id"
log="/work/build/fcitx5/runner-$run_id/check.log"
set -- docker run --rm --init --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --ulimit=core=0 --user="$(id -u):$(id -g)" \
    --tmpfs="/tmp:rw,exec,nosuid,nodev,size=3g,uid=$(id -u),gid=$(id -g)" \
    --mount "type=bind,source=$root,target=/work"
if [ -n "$external" ]; then
    set -- "$@" --mount "type=bind,source=$external,target=$external,readonly"
fi
set -- "$@" --mount "type=bind,source=$run_dir,target=/opt/atok-fcitx-build" --workdir /work \
    --env PYTHONDONTWRITEBYTECODE=1 --env HOME=/tmp/atok-test-home \
    --env ATOK_FCITX_BUILD_DIR=/opt/atok-fcitx-build --env ATOK_FCITX_LOG="$log"
if [ -n "$external" ]; then
    set -- "$@" --env "IIIMF_SOURCE_DIR=$external/source/trunk"
fi
# No product assets, Docker socket, host home, GUI sockets or session bus.
set -- "$@" "$image" \
    bash -o pipefail -c 'set -eu; mkdir -p /tmp/opencode "$HOME"; sh tools/docker/run-fcitx5.sh 2>&1 | tee "$ATOK_FCITX_LOG"'
"$@"
