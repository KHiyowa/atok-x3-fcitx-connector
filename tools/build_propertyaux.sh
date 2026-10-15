#!/bin/sh
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
IIIMF_SOURCE_DIR=${IIIMF_SOURCE_DIR:-${ATOK_EXTERNAL_DIR:+$ATOK_EXTERNAL_DIR/source/trunk}}
if [ -z "${IIIMF_SOURCE_DIR:-}" ]; then
    echo "set IIIMF_SOURCE_DIR to an external IIIMF source tree" >&2
    exit 2
fi
INCLUDE=$IIIMF_SOURCE_DIR/include
if [ ! -f "$INCLUDE/iiimcf.h" ]; then
    echo "IIIMF headers not found: $INCLUDE/iiimcf.h" >&2
    exit 2
fi
OUT=${ATOK_PROPERTYAUX_BUILD_DIR:-$ROOT/build/propertyaux}
mkdir -p "$OUT"
CC=${CC:-gcc}
CFLAGS="-m32 -std=gnu11 -Wall -Wextra -Werror -Wno-misleading-indentation -fno-strict-aliasing"

$CC $CFLAGS -fPIC -I"$INCLUDE" -I"$INCLUDE/iiimp" -I"$ROOT/src/ipc" -shared -Wl,-soname,libiiimcf.so.3 \
    -o "$OUT/libiiimcf.so.3" "$ROOT/src/propertyaux/shim.c" \
    "$ROOT/src/ipc/kana_baseline.c" "$ROOT/src/ipc/kana_save_policy.c"
ln -sf libiiimcf.so.3 "$OUT/libiiimcf.so"
$CC $CFLAGS -fPIC -shared -Wl,-soname,libiiimp.so.1 \
    -o "$OUT/libiiimp.so.1" "$ROOT/src/propertyaux/iiimp_stub.c"
$CC $CFLAGS -o "$OUT/propertyaux-launcher" "$ROOT/src/propertyaux/launcher.c"
$CC $CFLAGS -I"$INCLUDE" -I"$INCLUDE/iiimp" -rdynamic -pthread -ldl \
    -o "$OUT/test_style_queries" "$ROOT/tests/propertyaux/test_style_queries.c"
$CC $CFLAGS -I"$INCLUDE" -I"$INCLUDE/iiimp" -rdynamic -pthread -ldl \
    -o "$OUT/test_shim_contract" "$ROOT/tests/propertyaux/test_shim_contract.c"
$CC $CFLAGS -I"$INCLUDE" -I"$INCLUDE/iiimp" -rdynamic -pthread -ldl \
    -o "$OUT/test_shim_kana" "$ROOT/tests/propertyaux/test_shim_kana.c"
$CC $CFLAGS -I"$INCLUDE" -I"$INCLUDE/iiimp" -rdynamic -pthread -ldl \
    -o "$OUT/test_shim_real_kana" "$ROOT/tests/propertyaux/test_shim_real_kana.c"
printf 'PropertyAux native bridge build complete: %s\n' "$OUT"
