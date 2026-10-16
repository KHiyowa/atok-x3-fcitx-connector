#!/bin/sh
# Build the host Fcitx addon and native i386 worker in pinned, offline Docker images.
set -eu
[ "$#" -le 2 ] || { echo 'Usage: sh tools/package/build-installer-bundle.sh [ATOKX3_DIR [ATOKX3UP2_DIR]]' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
parent=$(dirname -- "$root")
atok=${1:-$parent/ATOKX3}
up2=${2:-$parent/atokx3up2}
atok=$(CDPATH= cd -- "$atok" && pwd)
up2=$(CDPATH= cd -- "$up2" && pwd)
case "$atok/" in "$root/"*) echo 'ATOKX3 must remain outside the repository' >&2; exit 1;; esac
case "$up2/" in "$root/"*) echo 'atokx3up2 must remain outside the repository' >&2; exit 1;; esac
[ "$(id -u)" = 1000 ] || { echo 'Build controller requires UID 1000' >&2; exit 1; }
test_image=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}
fcitx_image=${ATOK_FCITX_TEST_IMAGE:-atok-x3-fcitx5:resolute}
docker image inspect "$test_image" >/dev/null
docker image inspect "$fcitx_image" >/dev/null
mkdir -p "$root/build/worker"
docker run --rm --pull=never --network=none --read-only --cap-drop=ALL \
    --security-opt=no-new-privileges --user=1000:1000 \
    --tmpfs=/tmp:rw,exec,nosuid,nodev,size=384m,uid=1000,gid=1000 \
    --mount "type=bind,source=$root,target=/work" \
    --mount "type=bind,source=$atok,target=/assets/ATOKX3,readonly" \
    --workdir /work --env PYTHONDONTWRITEBYTECODE=1 "$test_image" \
      sh -c 'python3 tools/package/extract_iiimf_source.py /assets/ATOKX3/src/IIIMF/iiimf-trunk_r3104-js3.src.tar.gz /tmp/iiimf && IIIMF_SOURCE_DIR=/tmp/iiimf/trunk ATOK_WORKER_BUILD_DIR=/work/build/worker sh tools/build_worker.sh && IIIMF_SOURCE_DIR=/tmp/iiimf/trunk ATOK_PROPERTYAUX_BUILD_DIR=/work/build/installer-propertyaux sh tools/build_propertyaux.sh'
docker run --rm --pull=never --network=none --read-only --cap-drop=ALL \
    --security-opt=no-new-privileges --user=1000:1000 \
    --tmpfs=/tmp:rw,exec,nosuid,nodev,size=512m,uid=1000,gid=1000 \
    --mount "type=bind,source=$root,target=/work" \
    --workdir /work "$fcitx_image" \
    cmake -S /work -B /work/build/fcitx5 -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX=/usr -DFCITX_INSTALL_USE_FCITX_SYS_PATHS=ON -DBUILD_TESTING=OFF
docker run --rm --pull=never --network=none --read-only --cap-drop=ALL \
    --security-opt=no-new-privileges --user=1000:1000 \
    --tmpfs=/tmp:rw,exec,nosuid,nodev,size=512m,uid=1000,gid=1000 \
    --mount "type=bind,source=$root,target=/work" \
    --workdir /work "$fcitx_image" \
    cmake --build /work/build/fcitx5 -j2
printf 'PASS built addon and native worker (no host packages or settings changed).\n'
