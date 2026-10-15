#!/bin/sh
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR to the external investigation tree}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
runtime=$(CDPATH= cd -- "${ATOK_RUNTIME_DIR:-$external/connector-runtime}" && pwd)
stage=${ATOK_PROPERTYAUX_STAGE:-$root/build/kana-native-ready-20261014-04/propertyaux}
case "$runtime/" in "$root/"*|"$external/root/"*|"$external/update/"*) echo 'Runtime overlaps repository or original product tree' >&2; exit 1;; esac
[ "$(id -u)" = 1000 ] || { echo 'Existing IPC fixtures require UID 1000' >&2; exit 1; }
log_dir=${ATOK_PROPERTYAUX_LOG_DIR:-$root/build/propertyaux-real-kana}
mkdir -p /tmp/opencode "$log_dir"
if [ ! -e "$stage" ]; then
    mkdir -p "$stage"
    docker run --rm --init --pull=never --network=none --cap-drop=ALL \
        --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
        --mount "type=bind,source=$root,target=$root" \
        --mount "type=bind,source=$external,target=$external,readonly" \
        --env "IIIMF_SOURCE_DIR=$external/source/trunk" --env "ATOK_PROPERTYAUX_BUILD_DIR=$stage" \
        --workdir "$root" "${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
        tools/build_propertyaux.sh
fi
[ -x "$stage/test_shim_real_kana" ] || { echo "Build missing: $stage/test_shim_real_kana" >&2; exit 1; }
[ -x "$stage/propertyaux-launcher" ] || { echo "Build missing: $stage/propertyaux-launcher" >&2; exit 1; }
docker run --rm --init --pull=never --network=none --cap-drop=ALL \
    --security-opt=no-new-privileges --user="$(id -u):$(id -g)" \
    --group-add="$(stat -c %g /var/run/docker.sock)" \
    --mount "type=bind,source=/var/run/docker.sock,target=/var/run/docker.sock" \
    --mount "type=bind,source=$root,target=$root" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount "type=bind,source=/tmp/opencode,target=/tmp/opencode" \
    --env "ATOK_EXTERNAL_DIR=$external" --env "ATOK_RUNTIME_DIR=$runtime" \
    --env "ATOK_TEST_IMAGE=${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" \
    --env "ATOK_PROPERTYAUX_STAGE=$stage" --env "ATOK_PROPERTYAUX_LOG_DIR=$log_dir" \
    --env "ATOK_PROPERTYAUX_WORKER=${ATOK_PROPERTYAUX_WORKER:-$root/build/kana-native-ready-20261014-03/worker/atok-worker}" \
    --env ATOK_TEST_CONTAINER_LIBS=1 --workdir "$root" \
    "${ATOK_TEST_IMAGE:-atok-x3-test:bookworm}" python3 tools/propertyaux_real_kana_runner.py
