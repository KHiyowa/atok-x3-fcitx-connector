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
# Idle between complete frames must not terminate the worker. Partial
# header/payload and malformed/EOF cases must remain bounded.
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -I src/ipc \
    src/ipc/wire.c tests/unit/test_wire_idle.c -o build/unit/test_wire_idle
build/unit/test_wire_idle
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie -I src/ipc \
    src/ipc/wire.c tests/unit/test_wire_idle.c -o build/unit/test_wire_idle_sanitized
build/unit/test_wire_idle_sanitized
