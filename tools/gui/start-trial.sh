#!/bin/sh
set -eu
[ "$#" -eq 0 ] || { echo 'Usage: sh tools/gui/start-trial.sh' >&2; exit 2; }
: "${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR to the external investigation tree}"
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
if pgrep -u "$(id -u)" -x fcitx5 >/dev/null; then
    echo 'Fcitx5 is already running. Stop it manually per docs/gui-trial.md; no daemon was changed.' >&2
    exit 1
fi
session=$(sh "$root/tools/gui/prepare.sh" --path-only)
printf 'Fresh trial: %s\n' "$session"
worker_pid=
fcitx_pid=
cleanup() {
    trap - EXIT INT TERM HUP
    if [ -n "$fcitx_pid" ] && kill -0 "$fcitx_pid" 2>/dev/null; then
        kill -TERM "$fcitx_pid" 2>/dev/null || true
        wait "$fcitx_pid" 2>/dev/null || true
    fi
    if [ -n "$worker_pid" ] && kill -0 "$worker_pid" 2>/dev/null; then
        kill -TERM "$worker_pid" 2>/dev/null || true
        wait "$worker_pid" 2>/dev/null || true
    fi
    printf 'Trial daemons stopped. Logs: %s/fcitx.log and %s/worker.log\n' "$session" "$session"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
sh "$root/tools/gui/worker.sh" "$session" >"$session/controller.log" 2>&1 &
worker_pid=$!
deadline=$(( $(date +%s) + 25 ))
while [ ! -S "$session/ipc/worker.sock" ]; do
    if ! kill -0 "$worker_pid" 2>/dev/null || [ "$(date +%s)" -ge "$deadline" ]; then
        cat "$session/controller.log" >&2 || true
        echo 'Worker did not become ready; inspect trial logs. Do not reuse this trial.' >&2
        exit 1
    fi
    sleep 0.1
done
printf 'Fresh worker ready. Launching isolated Fcitx5...\n'
sh "$root/tools/gui/fcitx.sh" "$session" &
fcitx_pid=$!
deadline=$(( $(date +%s) + 20 ))
while ! grep -q 'Loaded addon atokx3' "$session/fcitx.log" 2>/dev/null; do
    if ! kill -0 "$fcitx_pid" 2>/dev/null || [ "$(date +%s)" -ge "$deadline" ]; then
        tail -n 80 "$session/fcitx.log" >&2 2>/dev/null || true
        echo 'Fcitx5 did not load atokx3. Inspect logs; do not reuse this trial.' >&2
        exit 1
    fi
    sleep 0.1
done
deadline=$(( $(date +%s) + 10 ))
until fcitx5-remote --check >/dev/null 2>&1; do
    if [ "$(date +%s)" -ge "$deadline" ] || ! kill -0 "$fcitx_pid" 2>/dev/null; then
        tail -n 80 "$session/fcitx.log" >&2 || true
        echo 'Fcitx5 D-Bus service did not become ready.' >&2
        exit 1
    fi
    sleep 0.1
done
fcitx5-remote -s atokx3
fcitx5-remote -o
printf '\nATOK addon loaded, selected, and activated.\n'
if [ "${ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY:-}" = 1 ]; then
    printf 'PropertyAux Save policy: ONLY the input method is saved; all other changed properties are discarded.\n'
fi
if [ "${ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE:-}" = 1 ]; then
    printf 'PropertyAux saves are forwarded in native payload form; fresh isolated store only. Behavior is not fully verified; no real user data is connected.\n'
fi
printf 'Now launch one NEW Qt 6 app from another terminal, for example:\n'
printf '  env QT_QPA_PLATFORM=wayland QT_IM_MODULE=fcitx kate --new\n'
printf 'Do not move focus to another window during composition; frontend reset currently disables this prototype.\n'
printf 'This terminal controls both trial daemons. Press Ctrl+C here to stop them.\n'
printf 'Trial logs: %s/fcitx.log, %s/worker.log, %s/controller.log\n' "$session" "$session" "$session"
while kill -0 "$fcitx_pid" 2>/dev/null && kill -0 "$worker_pid" 2>/dev/null; do
    sleep 1
done
echo 'A trial process exited; stopping the other. Use a new trial directory for any retry.' >&2
