#!/bin/sh
set -eu
mkdir -p build/unit
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -I src/ipc \
    src/ipc/wire.c tests/unit/test_wire.c -o build/unit/test_wire
build/unit/test_wire
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -I src/ipc \
    src/ipc/wire.c tests/unit/test_wire.c -o build/unit/test_wire_sanitized
build/unit/test_wire_sanitized
