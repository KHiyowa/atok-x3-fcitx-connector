#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
mkdir -p build/unit
source_c="$IIIMF_SOURCE_DIR/iiimsf/lib/iml/SunIMSubr.c"
before=$(sha256sum "$source_c")

# The overlay transform is strict and must leave the external source untouched.
PYTHONPATH="$PWD" python3 tests/unit/test_iiimf_sunimsubr_overlay.py "$source_c"

overlay_dir=$(mktemp -d "$PWD/build/unit/iiimf-caret-overlay.XXXXXX")
trap 'rm -rf "$overlay_dir"' EXIT HUP INT TERM
python3 tools/prepare_iiimf_sunimsubr_overlay.py "$source_c" "$overlay_dir/SunIMSubr.c"

# The unpatched caret path frees the feedback array, reads it while releasing
# the per-entry feedbacks, and frees the array again once a preedit exceeds
# the 512-unit cache. ASan must report that misuse in the original source.
${CC:-gcc} -m32 -std=gnu11 -g -fno-omit-frame-pointer \
    -DCARD32BIT=uint32_t -include stdint.h \
    -fsanitize=address,undefined -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -I "$IIIMF_SOURCE_DIR/include/iml" \
    -DSUNIMSUBR_SOURCE="\"$source_c\"" \
    tests/unit/test_iiimf_caret_extension.c -o build/unit/test_iiimf_caret_original_asan
if build/unit/test_iiimf_caret_original_asan; then
    echo 'expected the unpatched caret extension to trip ASan' >&2
    exit 1
fi

# The build-time overlay copy removes only the invalid early free.
${CC:-gcc} -m32 -std=gnu11 -g -fno-omit-frame-pointer \
    -DCARD32BIT=uint32_t -include stdint.h \
    -fsanitize=address,undefined -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -I "$IIIMF_SOURCE_DIR/include/iml" \
    -DSUNIMSUBR_SOURCE="\"$overlay_dir/SunIMSubr.c\"" \
    tests/unit/test_iiimf_caret_extension.c -o build/unit/test_iiimf_caret_overlay_asan
build/unit/test_iiimf_caret_overlay_asan

after=$(sha256sum "$source_c")
[ "$before" = "$after" ] || { echo 'external SunIMSubr.c was modified' >&2; exit 1; }
echo 'GREEN iiimf caret extension overlay'
