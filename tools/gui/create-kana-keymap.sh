#!/bin/sh
# User-invoked helper only; never edits system XKB files or existing keymaps.
set -eu
umask 077
[ "$#" -le 1 ] || { echo 'Usage: sh tools/gui/create-kana-keymap.sh [DESTINATION.xkb]' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
target=${1:-"${XDG_CONFIG_HOME:-$HOME/.config}/fcitx5/atokx3/kana.xkb"}
case "$target" in /*) ;; *) echo 'Use an absolute destination path' >&2; exit 2;; esac
mkdir -p -- "$(dirname -- "$target")"
# noclobber also refuses an existing symlink target; no overwrite option.
set -C
cat "$root/data/kana-custom.xkb" > "$target"
printf 'Created custom XKB keymap (edit this file):\n%s\n' "$target"
printf 'In Fcitx ATOK connector settings, set KanaKeymap to this absolute path.\n'
