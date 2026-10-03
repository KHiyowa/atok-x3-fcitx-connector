#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
python3 tools/probe/prepare_runtime.py
mkdir -p build/probe
for name in SunIMSubr SunIMSubr2 IMUtil; do
    gcc -m32 -std=gnu11 -g -ffunction-sections -fdata-sections \
        -DCARD32BIT=uint32_t -include stdint.h \
        -I "$IIIMF_SOURCE_DIR/include" -I "$IIIMF_SOURCE_DIR/include/iml" \
        -c "$IIIMF_SOURCE_DIR/iiimsf/lib/iml/$name.c" -o "build/probe/$name.o"
done
gcc -m32 -std=c11 -Wall -Wextra -g -rdynamic -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" tools/probe/le_probe.c src/host/atok_adapter.c \
    build/probe/SunIMSubr.o build/probe/SunIMSubr2.o build/probe/IMUtil.o \
    -ldl -pthread -o build/probe/le_probe
