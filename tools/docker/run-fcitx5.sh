#!/bin/sh
# Invoked inside the development container, not on the host.
set -eu
build_dir=${ATOK_FCITX_BUILD_DIR:-/tmp/atok-fcitx5-build}
date -u
fcitx5 --version
g++ --version
dpkg-query -W fcitx5 libfcitx5core-dev libfcitx5config-dev libfcitx5utils-dev cmake
cmake -S . -B "$build_dir/debug" -DCMAKE_BUILD_TYPE=Debug -DATOK_BUILD_DETAIL_VIEWER=ON
cmake --build "$build_dir/debug" -j2
ctest --test-dir "$build_dir/debug" --output-on-failure -V
python3 tests/unit/test_no_settings_prototype.py
python3 tests/unit/test_settings_schema.py
python3 tests/settings/test_kana_template.py
cmake -S . -B "$build_dir/sanitized" -DCMAKE_BUILD_TYPE=Debug -DATOK_SANITIZE=ON -DATOK_BUILD_DETAIL_VIEWER=ON
cmake --build "$build_dir/sanitized" -j2
ctest --test-dir "$build_dir/sanitized" --output-on-failure -V
python3 tools/audit_repository.py --working-tree
