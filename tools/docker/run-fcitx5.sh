#!/bin/sh
# Invoked inside the development container, not on the host.
set -eu
date -u
fcitx5 --version
g++ --version
dpkg-query -W fcitx5 libfcitx5core-dev libfcitx5config-dev libfcitx5utils-dev cmake
cmake -S . -B build/fcitx5 -DCMAKE_BUILD_TYPE=Debug
cmake --build build/fcitx5 -j2
ctest --test-dir build/fcitx5 --output-on-failure -V
python3 tests/unit/test_no_settings_prototype.py
python3 tests/unit/test_settings_schema.py
python3 tests/settings/test_kana_template.py
cmake -S . -B build/fcitx5-sanitized -DCMAKE_BUILD_TYPE=Debug -DATOK_SANITIZE=ON
cmake --build build/fcitx5-sanitized -j2
ctest --test-dir build/fcitx5-sanitized --output-on-failure -V
python3 tools/audit_repository.py --working-tree
