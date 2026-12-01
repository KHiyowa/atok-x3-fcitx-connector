#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
if [ -n "${ATOK_WORKER_BUILD_DIR:-}" ]; then
    WORKER_BUILD=$ATOK_WORKER_BUILD_DIR
else
    WORKER_BUILD=${ATOK_BUILD_DIR:-build}/worker
fi
# Diagnostic bundles compile the narrow content-private electronic-dictionary
# trace in by default. Ordinary worker builds stay silent without an explicit
# ATOK_ELECTRONIC_DIAG=1 (or the broader ATOK_IPC_DIAG=1) opt-in.
worker_diag_flag=
if [ "${ATOK_ELECTRONIC_DIAG_DEFAULT:-0}" = 1 ]; then
    worker_diag_flag='-DATOK_ELECTRONIC_DIAG_DEFAULT=1'
fi
mkdir -p "$WORKER_BUILD"
overlay_dir=$(mktemp -d "$WORKER_BUILD/iiimf-overlay.XXXXXX")
trap 'rm -rf "$overlay_dir"' EXIT HUP INT TERM
python3 tools/prepare_iiimf_sunimsubr_overlay.py \
    "$IIIMF_SOURCE_DIR/iiimsf/lib/iml/SunIMSubr.c" "$overlay_dir/SunIMSubr.c"
for name in SunIMSubr SunIMSubr2 IMUtil; do
    source="$IIIMF_SOURCE_DIR/iiimsf/lib/iml/$name.c"
    if [ "$name" = SunIMSubr ]; then source="$overlay_dir/SunIMSubr.c"; fi
    gcc -m32 -std=gnu11 -g -ffunction-sections -fdata-sections \
        -DCARD32BIT=uint32_t -include stdint.h \
        -I "$IIIMF_SOURCE_DIR/include" -I "$IIIMF_SOURCE_DIR/include/iml" \
        -c "$source" -o "$WORKER_BUILD/$name.o"
done
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -rdynamic -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/worker src/host/atok_adapter.c src/host/electronic_title.c \
    src/host/le_host.c src/host/local_fop.c src/host/native_store.c src/ipc/wire.c src/ipc/span_link_wire.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/worker/main.c src/worker/worker_dictionary.c src/worker/span_link_anchor.c \
    "$WORKER_BUILD/SunIMSubr.o" "$WORKER_BUILD/SunIMSubr2.o" "$WORKER_BUILD/IMUtil.o" \
    ${worker_diag_flag:+$worker_diag_flag} -ldl -pthread -o "$WORKER_BUILD/atok-worker"
