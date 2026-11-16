#!/bin/sh
set -eu
mkdir -p build/unit
gcc -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG -Isrc/worker \
    src/worker/span_link_anchor.c tests/unit/test_span_link_anchor_red.c \
    -o build/unit/test_span_link_anchor
build/unit/test_span_link_anchor
gcc -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie \
    -Isrc/worker src/worker/span_link_anchor.c \
    tests/unit/test_span_link_anchor_red.c -o build/unit/test_span_link_anchor_sanitized
build/unit/test_span_link_anchor_sanitized
