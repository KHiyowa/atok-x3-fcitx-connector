#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
mkdir -p build/unit
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    src/host/local_fop.c src/host/native_store.c tests/unit/test_readonly_fop.c \
    -o build/unit/test_readonly_fop
build/unit/test_readonly_fop
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    src/host/local_fop.c src/host/native_store.c tests/unit/test_readonly_guard_failures.c \
    -o build/unit/test_readonly_guard_failures
build/unit/test_readonly_guard_failures
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_readonly_worker_scope.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_readonly_worker_scope
build/unit/test_readonly_worker_scope
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_native_gui_scope.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_native_gui_scope
build/unit/test_native_gui_scope
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_bitmask_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_bitmask_worker
build/unit/test_bitmask_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_edict_readback_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_edict_readback_worker
build/unit/test_edict_readback_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -Isrc/ipc \
    tests/unit/test_dicset_profile.c src/ipc/dicset_profile.c \
    -o build/unit/test_dicset_profile
build/unit/test_dicset_profile
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_abbrev_readback_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_abbrev_readback_worker
build/unit/test_abbrev_readback_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_detail_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c \
    -o build/unit/test_detail_worker
build/unit/test_detail_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_homonym_group_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c -o build/unit/test_homonym_group_worker
build/unit/test_homonym_group_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_homonym_identity_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c -o build/unit/test_homonym_identity_worker
build/unit/test_homonym_identity_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_detail_dispatch.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c \
    -o build/unit/test_detail_dispatch
build/unit/test_detail_dispatch
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_dictionary_nested_scope_red.c \
    -o build/unit/test_dictionary_nested_scope_red
build/unit/test_dictionary_nested_scope_red
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_dictionary_nested_scope.c \
    -o build/unit/test_dictionary_nested_scope
build/unit/test_dictionary_nested_scope
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_dictionary_nested_scope.c \
    -o build/unit/test_dictionary_nested_scope_asan
build/unit/test_dictionary_nested_scope_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_current_span_stale.c src/worker/worker_dictionary.c src/host/atok_adapter.c \
    -o build/unit/test_current_span_stale
build/unit/test_current_span_stale
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_current_span_change.c src/worker/worker_dictionary.c src/host/atok_adapter.c \
    -o build/unit/test_current_span_change
build/unit/test_current_span_change
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_current_span_identity.c src/host/atok_adapter.c \
    -o build/unit/test_current_span_identity
build/unit/test_current_span_identity
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_prediction_dispatch.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c \
    -o build/unit/test_prediction_dispatch
build/unit/test_prediction_dispatch
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_explain_dispatch.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c \
    -o build/unit/test_explain_dispatch
build/unit/test_explain_dispatch
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_electronic_adapter.c src/host/atok_adapter.c -o build/unit/test_electronic_adapter
build/unit/test_electronic_adapter
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_electronic_diagnostics.c src/host/atok_adapter.c -o build/unit/test_electronic_diagnostics
build/unit/test_electronic_diagnostics
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_electronic_empty_host.c src/host/atok_adapter.c \
    -o build/unit/test_electronic_empty_host
build/unit/test_electronic_empty_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_electronic_collection.c src/worker/worker_dictionary.c src/host/atok_adapter.c src/host/electronic_title.c src/host/local_fop.c src/host/native_store.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c \
    -o build/unit/test_electronic_collection
build/unit/test_electronic_collection
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_audio_chunks.c src/worker/worker_dictionary.c -o build/unit/test_audio_chunks
build/unit/test_audio_chunks
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_electronic_order.c src/worker/worker_dictionary.c src/host/native_store.c src/ipc/dicset_profile.c \
    -o build/unit/test_electronic_order
TMPDIR="$(pwd)/build/unit" build/unit/test_electronic_order
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_electronic_title.c src/host/electronic_title.c -o build/unit/test_electronic_title
build/unit/test_electronic_title
# tests/unit/test_electronic_title_reader.c is an exclusive opt-in fixture.
# It writes synthetic files and must only run against an empty private tmpfs,
# never against installed product assets, so it is not registered here.
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_electronic_availability.c src/worker/worker_dictionary.c src/host/atok_adapter.c -o build/unit/test_electronic_availability
build/unit/test_electronic_availability
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_homonym_layout.c src/host/atok_adapter.c -o build/unit/test_homonym_layout
build/unit/test_homonym_layout
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_homonym_host.c src/host/atok_adapter.c -o build/unit/test_homonym_host
build/unit/test_homonym_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_rawdic_host.c src/host/atok_adapter.c \
    -o build/unit/test_rawdic_host
build/unit/test_rawdic_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_type26_resource_host.c src/host/atok_adapter.c src/ipc/rawdic_data.c \
    src/ipc/wire.c src/ipc/dicset_profile.c -o build/unit/test_type26_resource_host
build/unit/test_type26_resource_host
build/unit/test_type26_resource_host nested-resource-prebegin-failure
build/unit/test_type26_resource_host fixture-lifetime
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_type26_resource_host.c src/host/atok_adapter.c src/ipc/rawdic_data.c \
    src/ipc/wire.c src/ipc/dicset_profile.c -o build/unit/test_type26_resource_host_asan
build/unit/test_type26_resource_host_asan
build/unit/test_type26_resource_host_asan nested-resource-prebegin-failure
build/unit/test_type26_resource_host_asan fixture-lifetime
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_correction_capture_contract.c src/host/le_host.c \
    src/host/atok_adapter.c -ldl -o build/unit/test_correction_capture_contract
build/unit/test_correction_capture_contract
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_correction_select_restore_host.c src/host/atok_adapter.c \
    -o build/unit/test_correction_select_restore_host
build/unit/test_correction_select_restore_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host \
    tests/unit/test_correction_select_restore_host.c src/host/atok_adapter.c \
    -o build/unit/test_correction_select_restore_host_asan
build/unit/test_correction_select_restore_host_asan
