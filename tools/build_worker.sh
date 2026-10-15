#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
BUILD_ROOT=${ATOK_BUILD_DIR:-build}
mkdir -p "$BUILD_ROOT/worker"
for name in SunIMSubr SunIMSubr2 IMUtil; do
    gcc -m32 -std=gnu11 -g -ffunction-sections -fdata-sections \
        -DCARD32BIT=uint32_t -include stdint.h \
        -I "$IIIMF_SOURCE_DIR/include" -I "$IIIMF_SOURCE_DIR/include/iml" \
        -c "$IIIMF_SOURCE_DIR/iiimsf/lib/iml/$name.c" -o "$BUILD_ROOT/worker/$name.o"
done
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -rdynamic -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" src/host/atok_adapter.c src/host/le_host.c \
    src/host/local_fop.c src/ipc/wire.c src/ipc/aux_wire.c src/ipc/kana_save_policy.c src/ipc/dicset_profile.c src/worker/main.c \
    "$BUILD_ROOT/worker/SunIMSubr.o" "$BUILD_ROOT/worker/SunIMSubr2.o" "$BUILD_ROOT/worker/IMUtil.o" \
    -ldl -pthread -o "$BUILD_ROOT/worker/atok-worker"
