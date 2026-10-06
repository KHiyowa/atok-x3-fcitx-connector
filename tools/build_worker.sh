#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
mkdir -p build/worker
for name in SunIMSubr SunIMSubr2 IMUtil; do
    gcc -m32 -std=gnu11 -g -ffunction-sections -fdata-sections \
        -DCARD32BIT=uint32_t -include stdint.h \
        -I "$IIIMF_SOURCE_DIR/include" -I "$IIIMF_SOURCE_DIR/include/iml" \
        -c "$IIIMF_SOURCE_DIR/iiimsf/lib/iml/$name.c" -o "build/worker/$name.o"
done
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -rdynamic -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" src/host/atok_adapter.c src/host/le_host.c \
    src/host/local_fop.c src/ipc/wire.c src/worker/main.c src/worker/settings.c \
    build/worker/SunIMSubr.o build/worker/SunIMSubr2.o build/worker/IMUtil.o \
    -ldl -pthread -o build/worker/atok-worker
