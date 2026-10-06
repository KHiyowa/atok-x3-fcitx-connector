#!/bin/sh
# Trusted controller. Docker socket is powerful; not a security sandbox.
set -eu
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR}"
[ "$(id -u)" = 1000 ] || { echo 'Requires UID 1000' >&2; exit 1; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
external=$(CDPATH= cd -- "$ATOK_EXTERNAL_DIR" && pwd)
case "$external/" in "$root/"*) echo 'External assets overlap repository' >&2; exit 1;; esac
docker build -t atok-x3-test:bookworm "$root/tools/docker"
docker build -t atok-x3-settings:bookworm "$root/tools/docker/settings"
docker build -t atok-x3-fcitx5:26.04 "$root/tools/docker/fcitx5"
mkdir -p "$external/connector-runtime" "$external/connector-stores" "$external/connector-settings" /tmp/opencode
output=$(mktemp -d "$external/connector-settings/check-XXXXXXXX")
docker run --rm --pull=never --network=none --user=1000:1000 \
    --env "ATOK_EXTERNAL_DIR=$external" --env "IIIMF_SOURCE_DIR=$external/source/trunk" \
    --env PYTHONDONTWRITEBYTECODE=1 \
    --mount "type=bind,source=$root,target=$root" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount "type=bind,source=$external/connector-runtime,target=$external/connector-runtime" \
    --mount "type=bind,source=$output,target=$output" \
    --workdir "$root" atok-x3-test:bookworm sh -c \
    'make test probe worker && python3 tools/settings/extract_schema.py "$1/root/opt/atokx3/lib/client/xaux/PropertyAux" "$2/schema.json" && python3 tools/settings/make_policy.py "$2/schema.json" "$2/policy.bin" --verified-id g_InputCnvProfItem:0' \
    sh "$external" "$output"
docker run --rm --pull=never --network=none --user=1000:1000 --env HOME=/tmp \
    --mount "type=bind,source=$root,target=/work" \
    --mount type=bind,source=/tmp/opencode,target=/tmp/opencode \
    --workdir /work atok-x3-fcitx5:26.04 sh -c \
    'cmake -S . -B build/fcitx5 -DCMAKE_BUILD_TYPE=Debug && cmake --build build/fcitx5 -j2 && ctest --test-dir build/fcitx5 --output-on-failure'
docker run --rm --pull=never --network=none --cap-drop=ALL --security-opt=no-new-privileges \
    --user=1000:1000 --group-add="$(stat -c %g /var/run/docker.sock)" \
    --env "ATOK_EXTERNAL_DIR=$external" --env ATOK_TEST_IMAGE=atok-x3-test:bookworm \
    --env ATOK_TEST_CONTAINER_LIBS=1 --env QT_QPA_PLATFORM=offscreen --env PYTHONDONTWRITEBYTECODE=1 \
    --mount "type=bind,source=$root,target=$root" \
    --mount "type=bind,source=$external,target=$external,readonly" \
    --mount "type=bind,source=$external/connector-stores,target=$external/connector-stores" \
    --mount type=bind,source=/tmp/opencode,target=/tmp/opencode \
    --mount type=bind,source=/var/run/docker.sock,target=/var/run/docker.sock \
    --workdir "$root" atok-x3-settings:bookworm sh -c \
    '/usr/bin/python3 tests/unit/test_qt_settings.py && /usr/bin/python3 tests/ipc/check_property.py "$1/schema.json" --section "入力・変換" --key "漢字入力モード" && /usr/bin/python3 tests/ipc/check_settings_worker.py "$1/policy.bin" && /usr/bin/python3 tests/ipc/check_qt_settings.py "$1/schema.json" "$1/policy.bin" && /usr/bin/python3 tests/fcitx5/check_settings.py "$1/policy.bin" && /usr/bin/python3 tests/ipc/check_qt_settings.py "$1/schema.json" "$1/policy.bin" --broker && /usr/bin/python3 tools/audit_repository.py --working-tree' \
    sh "$output"
python3 "$root/tools/settings/trial_assets.py" record "$external" "$output"
printf 'PASS settings checks. External schema and policy: %s\n' "$output"
