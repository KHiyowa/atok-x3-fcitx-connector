#!/bin/sh
set -eu
mkdir -p build/unit /tmp/opencode
gcc -m32 -std=c11 -Wall -Wextra -Werror -Isrc/host tests/unit/test_account.c -o build/unit/test_account
build/unit/test_account
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-pie -no-pie -Isrc/host tests/unit/test_account.c -o build/unit/test_account_sanitized
build/unit/test_account_sanitized
gcc -m32 -std=c11 -Wall -Wextra -Werror -Isrc/host src/host/native_store.c tests/unit/test_native_store.c -o build/unit/test_native_store
build/unit/test_native_store
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-pie -no-pie -Isrc/host src/host/native_store.c tests/unit/test_native_store.c -o build/unit/test_native_store_sanitized
build/unit/test_native_store_sanitized
