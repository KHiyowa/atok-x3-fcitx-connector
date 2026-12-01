#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
CC=${CC:-gcc}
mkdir -p build/unit

# CC may include the parent's non-PIE flags (for example,
# "gcc -fno-pie -no-pie"); word splitting intentionally treats it as argv.
set -- $CC
common="-m32 -std=c11 -Wall -Wextra -Werror -g -ffunction-sections -fdata-sections -Wl,--gc-sections"
sources="tests/unit/test_dicset_inline_utf8.c src/host/atok_adapter.c src/host/electronic_title.c src/host/local_fop.c src/host/native_store.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/worker/worker_dictionary.c build/worker/SunIMSubr.o build/worker/SunIMSubr2.o build/worker/IMUtil.o"

# Keep a plain 32-bit build as well as a separately instrumented execution.
$@ $common -I"$IIIMF_SOURCE_DIR/include" $sources -ldl -pthread \
    -o build/unit/test_dicset_inline_utf8_debug
build/unit/test_dicset_inline_utf8_debug

$@ $common -fsanitize=address,undefined -fno-pie -no-pie \
    -I"$IIIMF_SOURCE_DIR/include" $sources -ldl -pthread \
    -o build/unit/test_dicset_inline_utf8_asan
ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1}" \
    build/unit/test_dicset_inline_utf8_asan
