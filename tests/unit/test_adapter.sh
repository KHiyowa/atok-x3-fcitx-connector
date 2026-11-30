#!/bin/sh
set -eu
: "${IIIMF_SOURCE_DIR:?Set IIIMF_SOURCE_DIR to an external IIIMF source tree}"
mkdir -p build/unit
gcc -m32 -std=c11 -Wall -Wextra -Werror -g \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_adapter.c -o build/unit/test_adapter
build/unit/test_adapter
# Non-PIE avoids intermittent ASan startup failures observed in Docker.
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_adapter.c -o build/unit/test_adapter_sanitized
build/unit/test_adapter_sanitized
# Byway/prediction adapter test. Permanent C32 (worker ABI) plus 64bit
# ASan/UBSan non-PIE registration; both modes must pass on every run.
gcc -m32 -std=c11 -Wall -Wextra -Werror -g \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_prediction_adapter.c -o build/unit/test_prediction_adapter
build/unit/test_prediction_adapter
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_prediction_adapter.c -o build/unit/test_prediction_adapter_sanitized
build/unit/test_prediction_adapter_sanitized
# Proofreading explanation (0x87 ExplainView) cache: permanent C32 (worker
# ABI) plus 64bit ASan/UBSan non-PIE ownership/decode coverage.
gcc -m32 -std=c11 -Wall -Wextra -Werror -g \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_explain_adapter.c -o build/unit/test_explain_adapter
build/unit/test_explain_adapter
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_explain_adapter.c -o build/unit/test_explain_adapter_sanitized
build/unit/test_explain_adapter_sanitized
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_homonym_layout.c -o build/unit/test_homonym_layout_sanitized
build/unit/test_homonym_layout_sanitized
# LE HomonymID columns are the candidate/group identity: permanent C32 plus
# 64bit ASan/UBSan non-PIE retention and pairing coverage.
gcc -m32 -std=c11 -Wall -Wextra -Werror -g \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_homonym_identity.c -o build/unit/test_homonym_identity
build/unit/test_homonym_identity
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_homonym_identity.c -o build/unit/test_homonym_identity_sanitized
build/unit/test_homonym_identity_sanitized
# Electronic dictionary metadata is optional. Keep the oversized and duplicate
# rejection paths in the permanent suite, including the host-level result-
# required callback regression (both default oversized and duplicate modes).
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_electronic_adapter.c -o build/unit/test_electronic_adapter
build/unit/test_electronic_adapter
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host \
    src/host/atok_adapter.c tests/unit/test_electronic_adapter.c -o build/unit/test_electronic_adapter_sanitized
build/unit/test_electronic_adapter_sanitized
gcc -m32 -std=c11 -Wall -Wextra -Werror -g -ffunction-sections -fdata-sections \
    -Wl,--gc-sections -I "$IIIMF_SOURCE_DIR/include" -I src/host -I src/worker \
    tests/unit/test_electronic_metadata_nonfatal_red.c src/host/atok_adapter.c \
    -o build/unit/test_electronic_metadata_nonfatal
build/unit/test_electronic_metadata_nonfatal
build/unit/test_electronic_metadata_nonfatal duplicate
gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -fno-pie -no-pie \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I "$IIIMF_SOURCE_DIR/include" -I src/host -I src/worker \
    tests/unit/test_electronic_metadata_nonfatal_red.c src/host/atok_adapter.c \
    -o build/unit/test_electronic_metadata_nonfatal_sanitized
build/unit/test_electronic_metadata_nonfatal_sanitized
build/unit/test_electronic_metadata_nonfatal_sanitized duplicate
