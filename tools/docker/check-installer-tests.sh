#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
host_version=$(sed -n 's/^VERSION_ID=//p' /etc/os-release 2>/dev/null | head -n 1 | tr -d '"')
case "$host_version" in
    26.10|26.10.*) default_image=atok-x3-test:2610 ;;
    *) default_image=atok-x3-test:2604 ;;
esac
image=${ATOK_TEST_IMAGE:-$default_image}

docker run --rm --pull=never --network=none --read-only --cap-drop=ALL \
    --security-opt=no-new-privileges \
    --user="$(id -u):$(id -g)" \
    --tmpfs=/tmp:rw,nosuid,nodev,uid=1000,gid=1000 \
    --mount "type=bind,source=$root,target=/work,readonly" \
    --workdir /work "$image" sh -c '
        set -eu
        mkdir -p /tmp/opencode
        python3 tests/unit/test_installer_main_port.py
        python3 -m unittest discover -s tests/unit -p "test_installed_common*.py"
        python3 -m unittest discover -s tests/unit -p "test_installed_stage*.py"
        python3 -m unittest discover -s tests/unit -p "test_installed_install*.py"
        python3 -m unittest discover -s tests/unit -p "test_installed_gtk2*.py"
        python3 -m unittest discover -s tests/unit -p "test_installed_dicut*.py"
        python3 -m unittest discover -s tests/unit -p "test_installed_gui_lock.py"
        python3 tests/unit/test_native_gui_test_wiring.py
        python3 tests/package/check_install.py
        python3 tests/package/check_updated_systemdic.py
    '
