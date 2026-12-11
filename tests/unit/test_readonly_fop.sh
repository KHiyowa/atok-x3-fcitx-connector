#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
mkdir -p build/unit
python3 tests/unit/test_kigo_profile.py
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/ipc \
    tests/unit/test_span_link_wire_red.c src/ipc/span_link_wire.c src/ipc/wire.c \
    -o build/unit/test_span_link_wire
build/unit/test_span_link_wire
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/ipc \
    tests/unit/test_span_link_wire_red.c src/ipc/span_link_wire.c src/ipc/wire.c \
    -o build/unit/test_span_link_wire_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_span_link_wire_asan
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
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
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
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_bitmask_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_bitmask_worker_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_bitmask_worker_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_bitmask_bulk_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_bitmask_bulk_worker
build/unit/test_bitmask_bulk_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_bitmask_bulk_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_bitmask_bulk_worker_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_bitmask_bulk_worker_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_candidate_count_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_candidate_count_worker
build/unit/test_candidate_count_worker
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_candidate_count_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_candidate_count_worker_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_candidate_count_worker_asan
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
    tests/unit/test_candidate_key_readback_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_candidate_key_readback_worker
build/unit/test_candidate_key_readback_worker
build/unit/test_candidate_key_readback_worker --legacy
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_candidate_key_readback_worker.c src/worker/worker_dictionary.c src/host/local_fop.c src/host/native_store.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/rawdic_data.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/dicset_profile.c \
    -o build/unit/test_candidate_key_readback_worker_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_candidate_key_readback_worker_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_candidate_key_readback_worker_asan --legacy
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
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker \
    tests/unit/test_electronic_empty_host.c src/host/atok_adapter.c \
    -o build/unit/test_electronic_empty_host
build/unit/test_electronic_empty_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc \
    tests/unit/test_electronic_collection.c src/worker/worker_dictionary.c src/host/atok_adapter.c src/host/electronic_title.c src/host/local_fop.c src/host/native_store.c src/ipc/dicset_profile.c src/ipc/rawdic_data.c \
    -o build/unit/test_electronic_collection
build/unit/test_electronic_collection
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_type22_weak_host.c src/worker/worker_dictionary.c \
    -o build/unit/test_type22_weak_host
build/unit/test_type22_weak_host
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
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker \
    tests/unit/test_homonym_host.c src/host/atok_adapter.c -o build/unit/test_homonym_host
build/unit/test_homonym_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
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
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker \
    tests/unit/test_correction_capture_contract.c src/host/le_host.c \
    src/host/atok_adapter.c -ldl -o build/unit/test_correction_capture_contract
build/unit/test_correction_capture_contract
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker \
    tests/unit/test_span_link_host_contract_red.c src/host/le_host.c \
    src/host/atok_adapter.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_host_contract
build/unit/test_span_link_host_contract
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker \
    tests/unit/test_correction_select_restore_host.c src/host/atok_adapter.c \
    src/worker/span_link_anchor.c -o build/unit/test_correction_select_restore_host
build/unit/test_correction_select_restore_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG -ffunction-sections -fdata-sections \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker \
    tests/unit/test_correction_select_restore_host.c src/host/atok_adapter.c \
    src/worker/span_link_anchor.c -o build/unit/test_correction_select_restore_host_asan
build/unit/test_correction_select_restore_host_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DWORKER_DICTIONARY_TESTING \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_tx.c src/worker/worker_dictionary.c src/host/atok_adapter.c \
    -o build/unit/test_type26_schema2_tx
for mode in order empty-prefix empty-prefix-becomes-nonempty empty-prefix-input-change rotate identity-gap identity-partial dup-path select-fail restore-fail \
    input-drift body-alias output-seen invalid-body owned-result schema2-wire \
    schema2-bad-id schema2-duplicate-id schema2-empty-name schema2-empty-body \
    schema2-invalid-utf16 schema2-resource-state schema2-path schema2-duplicate-path \
    schema2-empty-title schema2-title-limit schema2-entry-limit schema2-selected-index \
    schema2-capacity render-schema1 \
    single-cached unset-rotate missing-profile missing-utf8 restore-priority \
    heading-drift output-restore-fail detail-only request-flags profile-read-fail; do
    build/unit/test_type26_schema2_tx "$mode"
done
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_host_republish_probe.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_host_republish_probe
build/unit/test_host_republish_probe
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -fsanitize=address,undefined -g -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_host_republish_probe.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c src/ipc/kana_save_policy.c \
    src/ipc/native_save_policy.c src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_host_republish_probe_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_host_republish_probe_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_host.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl -o build/unit/test_span_link_host
build/unit/test_span_link_host
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_restore_r3_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_restore_r3
build/unit/test_span_link_restore_r3
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_provenance_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_provenance
build/unit/test_span_link_provenance
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -fsanitize=address,undefined -fno-omit-frame-pointer -g -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_provenance_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_provenance_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_span_link_provenance_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -fsanitize=address,undefined \
    -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_host.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl -o build/unit/test_span_link_host_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_span_link_host_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -fsanitize=address,undefined \
    -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_restore_r3_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_restore_r3_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_span_link_restore_r3_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_lease_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_lease
build/unit/test_span_link_lease
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -fsanitize=address,undefined \
    -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_lease_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_lease_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_span_link_lease_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_chain_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_chain
build/unit/test_span_link_chain
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -fsanitize=address,undefined \
    -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_span_link_chain_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_span_link_chain_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_span_link_chain_asan
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DWORKER_DICTIONARY_TESTING \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_tx.c src/worker/worker_dictionary.c src/host/atok_adapter.c \
    -o build/unit/test_type26_schema2_tx_asan
for mode in order empty-prefix empty-prefix-becomes-nonempty empty-prefix-input-change rotate identity-gap identity-partial dup-path select-fail restore-fail \
    input-drift body-alias output-seen invalid-body owned-result schema2-wire \
    schema2-bad-id schema2-duplicate-id schema2-empty-name schema2-empty-body \
    schema2-invalid-utf16 schema2-resource-state schema2-path schema2-duplicate-path \
    schema2-empty-title schema2-title-limit schema2-entry-limit schema2-selected-index \
    schema2-capacity render-schema1 \
    single-cached unset-rotate missing-profile missing-utf8 restore-priority \
    heading-drift output-restore-fail detail-only request-flags profile-read-fail; do
    ASAN_OPTIONS=detect_leaks=1 build/unit/test_type26_schema2_tx_asan "$mode"
done
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DWORKER_DICTIONARY_TESTING \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_tx_host.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_tx_host
for mode in h-order h-empty-prefix h-empty-prefix-output-sticky h-empty-prefix-becomes-nonempty h-empty-prefix-input-change h-duplicate-path h-rotate-during-select h-rotate-prefix-republish h-select-bad-body h-input-mutate h-input-safe-restore-refused h-output-raw h-output-commit h-output-input-mutate dispatch-schema2 dispatch-schema2-input-drift dispatch-schema2-unknown-no-notice dispatch-schema2-select-failed-key; do
    build/unit/test_type26_schema2_tx_host "$mode"
done
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DWORKER_DICTIONARY_TESTING \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_tx_host.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_tx_host_asan
for mode in h-order h-empty-prefix h-empty-prefix-output-sticky h-empty-prefix-becomes-nonempty h-empty-prefix-input-change h-duplicate-path h-rotate-during-select h-rotate-prefix-republish h-select-bad-body h-input-mutate h-input-safe-restore-refused h-output-raw h-output-commit h-output-input-mutate dispatch-schema2 dispatch-schema2-input-drift dispatch-schema2-unknown-no-notice dispatch-schema2-select-failed-key; do
    ASAN_OPTIONS=detect_leaks=1 build/unit/test_type26_schema2_tx_host_asan "$mode"
done
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DWORKER_DICTIONARY_TESTING \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_audio_red.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/span_link_wire.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_audio
for mode in dispatch-span-link-restore-failed dispatch-span-link-published-map \
     dispatch-type22-schema1 dispatch-type22-root-q27 \
     dispatch-type22-flags0-key dispatch-type22-origin-mismatch-key \
     dispatch-type22-id-gap dispatch-type22-middle-skip dispatch-type22-capture-outside \
     dispatch-type22-restore-failure-notice \
     dispatch-type22-omitted-selected-schema1 \
     dispatch-type22-omitted-selected-schema2 \
     dispatch-span-link-nonroot dispatch-span-link-nonroot-resources \
     dispatch-span-link-nonroot-restore-failure dispatch-span-link-nonroot-resource-output \
     dispatch-span-link-nonroot-ordered \
     dispatch-span-link-resource-input-drift \
     dispatch-span-link-resource-output dispatch-span-link-lease-reuse \
     dispatch-span-link-chain-two dispatch-span-link-chain-mid-fail \
     dispatch-span-link-chain-depth dispatch-span-link-chain-output-mid \
     span-link-stage-audio span-link-send-staged-audio \
     selfcheck-rawdic dispatch-schema2 dispatch-schema2-input-drift \
    dispatch-schema2-unknown-no-notice dispatch-schema2-select-failed-key \
    dispatch-schema2-resources dispatch-schema2-publish-success \
    dispatch-schema2-publish-fail-after-114 \
    dispatch-schema2-publish-grant-consumed \
    dispatch-schema2-publish-capture-drift \
    dispatch-schema2-publish-render-failed \
    dispatch-schema2-publish-audio-failed \
    dispatch-schema2-publish-select-failed \
    dispatch-schema2-publish-input-drift \
    dispatch-schema2-publish-output-seen \
    dispatch-schema2-publish-replaces-old-root \
    dispatch-schema2-publish-empty-prefix \
    dispatch-schema2-audio-fail dispatch-schema2-audio-partial \
    dispatch-schema2-audio-same-key dispatch-schema2-images-eight \
    dispatch-schema2-images-limit-split dispatch-schema2-image-sound-real-image \
    dispatch-schema2-image-sound-real-image-limit-split dispatch-schema2-entry-budgets \
    dispatch-schema2-base-missing dispatch-schema2-shared-budget \
    dispatch-schema2-resource-input-drift dispatch-schema2-resource-output \
    dispatch-schema2-image-format-zero dispatch-schema2-image-empty \
    dispatch-schema2-image-audio-format dispatch-schema2-image-sound-collision \
    renderer-regressions render-over-8m send-audio-declaration-mismatch send-audio-over-8m \
    h-order h-duplicate-path h-rotate-during-select h-rotate-prefix-republish \
    h-select-bad-body h-input-mutate h-input-safe-restore-refused \
    h-output-raw h-output-commit h-output-input-mutate; do
    build/unit/test_type26_schema2_audio "$mode"
done
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DTEST_MISSING_SPAN_CAPTURE \
    -DWORKER_DICTIONARY_TESTING -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_audio_red.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/span_link_wire.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_audio_missing_span_capture
build/unit/test_type26_schema2_audio_missing_span_capture dispatch-missing-span-capture
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DTEST_MISSING_ORDERED_RESTORE \
    -DWORKER_DICTIONARY_TESTING -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_audio_red.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/span_link_wire.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_audio_missing_ordered_restore
build/unit/test_type26_schema2_audio_missing_ordered_restore dispatch-missing-ordered-restore
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DTEST_MISSING_SEARCH_NEXT \
    -DWORKER_DICTIONARY_TESTING -fsanitize=address,undefined -fno-omit-frame-pointer \
    -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_audio_red.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/span_link_wire.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_audio_missing_search_next
ASAN_OPTIONS=detect_leaks=1 build/unit/test_type26_schema2_audio_missing_search_next \
    dispatch-missing-search-next
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DWORKER_DICTIONARY_TESTING \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_audio_red.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/span_link_wire.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_audio_asan
for mode in dispatch-span-link-restore-failed dispatch-span-link-published-map \
     dispatch-type22-schema1 dispatch-type22-root-q27 \
     dispatch-type22-flags0-key dispatch-type22-origin-mismatch-key \
     dispatch-type22-id-gap dispatch-type22-middle-skip dispatch-type22-capture-outside \
     dispatch-type22-restore-failure-notice \
     dispatch-type22-omitted-selected-schema1 \
     dispatch-type22-omitted-selected-schema2 \
     dispatch-span-link-nonroot dispatch-span-link-nonroot-resources \
     dispatch-span-link-nonroot-restore-failure dispatch-span-link-nonroot-resource-output \
     dispatch-span-link-nonroot-ordered \
     dispatch-span-link-resource-input-drift \
     dispatch-span-link-resource-output dispatch-span-link-lease-reuse \
     dispatch-span-link-chain-two dispatch-span-link-chain-mid-fail \
     dispatch-span-link-chain-depth dispatch-span-link-chain-output-mid \
     span-link-stage-audio span-link-send-staged-audio \
     selfcheck-rawdic dispatch-schema2 dispatch-schema2-input-drift \
    dispatch-schema2-unknown-no-notice dispatch-schema2-select-failed-key \
    dispatch-schema2-resources dispatch-schema2-publish-success \
    dispatch-schema2-publish-fail-after-114 \
    dispatch-schema2-publish-grant-consumed \
    dispatch-schema2-publish-capture-drift \
    dispatch-schema2-publish-render-failed \
    dispatch-schema2-publish-audio-failed \
    dispatch-schema2-publish-select-failed \
    dispatch-schema2-publish-input-drift \
    dispatch-schema2-publish-output-seen \
    dispatch-schema2-publish-replaces-old-root \
    dispatch-schema2-publish-empty-prefix \
    dispatch-schema2-audio-fail dispatch-schema2-audio-partial \
    dispatch-schema2-audio-same-key dispatch-schema2-images-eight \
    dispatch-schema2-images-limit-split dispatch-schema2-image-sound-real-image \
    dispatch-schema2-image-sound-real-image-limit-split dispatch-schema2-entry-budgets \
    dispatch-schema2-base-missing dispatch-schema2-shared-budget \
    dispatch-schema2-resource-input-drift dispatch-schema2-resource-output \
    dispatch-schema2-image-format-zero dispatch-schema2-image-empty \
    dispatch-schema2-image-audio-format dispatch-schema2-image-sound-collision \
    renderer-regressions render-over-8m send-audio-declaration-mismatch send-audio-over-8m \
    h-order h-duplicate-path h-rotate-during-select h-rotate-prefix-republish \
    h-select-bad-body h-input-mutate h-input-safe-restore-refused \
    h-output-raw h-output-commit h-output-input-mutate; do
    ASAN_OPTIONS=detect_leaks=1 build/unit/test_type26_schema2_audio_asan "$mode"
done
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DTEST_MISSING_SPAN_CAPTURE \
    -DWORKER_DICTIONARY_TESTING \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_audio_red.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/span_link_wire.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_audio_missing_span_capture_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_type26_schema2_audio_missing_span_capture_asan \
    dispatch-missing-span-capture
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -DTEST_MISSING_ORDERED_RESTORE \
    -DWORKER_DICTIONARY_TESTING \
    -fsanitize=address,undefined -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/worker -Isrc/ipc \
    tests/unit/test_type26_schema2_audio_red.c src/worker/worker_dictionary.c \
    src/host/atok_adapter.c src/host/electronic_title.c src/worker/span_link_anchor.c src/ipc/aux_wire.c \
    src/ipc/span_link_wire.c src/ipc/kana_save_policy.c src/ipc/native_save_policy.c src/ipc/kana_baseline.c -ldl \
    -o build/unit/test_type26_schema2_audio_missing_ordered_restore_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_type26_schema2_audio_missing_ordered_restore_asan \
    dispatch-missing-ordered-restore
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_host_cache_lifecycle_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_host_cache_lifecycle
build/unit/test_host_cache_lifecycle
${CC:-gcc} -m32 -std=c11 -Wall -Wextra -Werror -UNDEBUG \
    -ffunction-sections -fdata-sections -fsanitize=address,undefined \
    -fno-omit-frame-pointer -g -fno-pie -no-pie -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -Isrc/host -Isrc/ipc -Isrc/worker \
    tests/unit/test_host_cache_lifecycle_red.c src/host/atok_adapter.c \
    src/host/electronic_title.c src/ipc/aux_wire.c src/ipc/wire.c \
    src/ipc/kana_save_policy.c src/ipc/native_save_policy.c \
    src/ipc/kana_baseline.c src/worker/span_link_anchor.c -ldl \
    -o build/unit/test_host_cache_lifecycle_asan
ASAN_OPTIONS=detect_leaks=1 build/unit/test_host_cache_lifecycle_asan
