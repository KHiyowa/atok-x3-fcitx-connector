#!/bin/sh
set -eu
mkdir -p build/unit
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -I src/ipc \
    src/ipc/wire.c tests/unit/test_wire.c -o build/unit/test_wire
build/unit/test_wire
# Keep the same non-PIE sanitizer setup as the adapter test.
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie -I src/ipc \
    src/ipc/wire.c tests/unit/test_wire.c -o build/unit/test_wire_sanitized
build/unit/test_wire_sanitized
