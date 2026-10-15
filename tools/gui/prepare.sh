#!/bin/sh
# Run manually by the user. No daemon or desktop settings are changed.
set -eu
umask 077
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
[ "$#" -le 1 ] || { echo 'Usage: sh tools/gui/prepare.sh [--path-only]' >&2; exit 2; }
path_only=${1:-}
[ -z "$path_only" ] || [ "$path_only" = --path-only ] || { echo 'Unknown option' >&2; exit 2; }
fcitx_build=${ATOK_FCITX_BUILD_DIR:-$root/build/fcitx5}
[ -f "$fcitx_build/atokx3.so" ] || { echo 'Selected addon build is missing atokx3.so' >&2; exit 1; }
mkdir -p /tmp/opencode
session=$(mktemp -d /tmp/opencode/atok-gui-XXXXXXXX)
mkdir "$session/config" "$session/data" "$session/addon" "$session/backup" "$session/ipc"
original=${FCITX_CONFIG_HOME:-${XDG_CONFIG_HOME:-$HOME/.config}/fcitx5}
printf '%s\n' "$original" > "$session/backup/original-path"
if [ -e "$original" ] || [ -L "$original" ]; then
    # Preserve symlinks rather than following them into other user data.
    cp -a -- "$original" "$session/backup/fcitx5"
    printf 'present\n' > "$session/backup/state"
else
    printf 'absent\n' > "$session/backup/state"
fi
cp -- "$fcitx_build/atokx3.so" "$session/addon/atokx3.so"
mkdir "$session/data/addon" "$session/data/inputmethod"
cp -- "$root/data/atokx3-addon.conf" "$session/data/addon/atokx3.conf"
cp -- "$root/data/atokx3-inputmethod.conf" "$session/data/inputmethod/atokx3.conf"
cat > "$session/config/profile" <<'EOF'
[Groups/0]
Name=ATOK isolated test
Default Layout=us
DefaultIM=atokx3

[Groups/0/Items/0]
Name=keyboard-us
Layout=

[Groups/0/Items/1]
Name=atokx3
Layout=

[GroupOrder]
0=ATOK isolated test
EOF
if [ "$path_only" = --path-only ]; then
    printf '%s\n' "$session"
else
    printf 'Trial directory (keep this path; do not delete until recovery):\n%s\n' "$session"
    printf 'Original config unchanged; backup is private and must not be committed.\n'
fi
