#!/bin/sh
set -eu
mkdir -p build/unit
gcc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    tests/unit/test_settings.c src/worker/settings.c src/ipc/wire.c -o build/unit/test_settings
build/unit/test_settings
python3 tests/unit/test_settings_schema.py
