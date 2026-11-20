#!/bin/sh
set -eu

worker=$1
mode=$2
shift 2

disabled=$(env -u ATOK_SPAN_DIAG "$worker" "$mode" 2>&1)
test -z "$disabled"

enabled=$(ATOK_SPAN_DIAG=1 "$worker" "$mode" 2>&1)
for expected in "$@"; do
    printf '%s\n' "$enabled" | grep -Fqx "$expected"
done
printf '%s\n' "$enabled" | while IFS= read -r actual; do
    allowed=0
    case "$actual" in
        "ATOK_SPAN_DIAG event=q26 reason=root_published"|"ATOK_SPAN_DIAG event=q26 reason=link_root_ready")
            allowed=1
            ;;
    esac
    for expected in "$@"; do
        test "$actual" != "$expected" || allowed=1
    done
    test "$allowed" -eq 1
done
case "$enabled" in
    *word*|*sentinel*)
        echo "span diagnostic leaked test content" >&2
        exit 1
        ;;
esac
