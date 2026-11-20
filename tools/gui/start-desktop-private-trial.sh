#!/bin/sh
# Temporary foreground trial on the user's already-authorized desktop.
# Never stop or replace an existing Fcitx instance; the user must stop it first.
set -eu
umask 077
[ "$#" -eq 0 ] || { echo 'Usage: sh tools/gui/start-desktop-private-trial.sh' >&2; exit 2; }

root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
artifacts=${ATOK_GUI_TRIAL_ARTIFACTS:-/tmp/opencode/gui-private-build-20261118T134056Z-28824/artifacts}
external=${ATOK_EXTERNAL_DIR:?Set ATOK_EXTERNAL_DIR to the external product investigation tree}
external=$(CDPATH= cd -- "$external" && pwd)
worker_build="$artifacts/worker32"
host_home=${HOME:?HOME is required for safe XAUTHORITY screening}
host_bus=${DBUS_SESSION_BUS_ADDRESS:?DBUS_SESSION_BUS_ADDRESS is required}
host_display=${DISPLAY:-}
host_runtime=${XDG_RUNTIME_DIR:-}
host_xauthority=${XAUTHORITY:-}
safe_path=/usr/bin:/bin
[ -n "$host_display" ] || { echo 'DISPLAY is required; this runner uses only the X11/XWayland route.' >&2; exit 1; }
[ "$(id -u)" = 1000 ] && [ "$(id -g)" = 1000 ] || {
    echo 'The existing worker controller requires host UID/GID 1000.' >&2; exit 1;
}

# Reject before creating a trial directory, copying artifacts, or invoking Docker.
pgrep_binary=$(command -v pgrep) || { echo 'pgrep is unavailable.' >&2; exit 1; }
busctl_binary=$(command -v busctl) || { echo 'busctl is unavailable.' >&2; exit 1; }
docker_binary=$(command -v docker) || { echo 'Docker CLI not found.' >&2; exit 1; }
fcitx_binary=$(command -v fcitx5) || { echo 'fcitx5 executable not found.' >&2; exit 1; }
pgrep_binary=$(readlink -f "$pgrep_binary")
busctl_binary=$(readlink -f "$busctl_binary")
docker_binary=$(readlink -f "$docker_binary")
fcitx_binary=$(readlink -f "$fcitx_binary")
if /usr/bin/env -i PATH="$safe_path" "$pgrep_binary" -u "$(id -u)" -x fcitx5 >/dev/null 2>&1; then
    echo 'Fcitx5 is running. Stop it manually, then retry; nothing was changed.' >&2
    exit 1
else
    pgrep_status=$?
    [ "$pgrep_status" -eq 1 ] || {
        echo 'Cannot inspect same-UID fcitx5 processes; refusing startup.' >&2; exit 1;
    }
fi
bus_has_owner=$(/usr/bin/env -i PATH="$safe_path" "$busctl_binary" --address="$host_bus" call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus NameHasOwner s org.fcitx.Fcitx5 2>/dev/null) || {
    echo 'Cannot inspect the selected session bus; refusing startup.' >&2; exit 1;
}
case "$bus_has_owner" in
    'b true') echo 'The selected session bus already has an Fcitx5 owner; refusing startup.' >&2; exit 1 ;;
    'b false') ;;
    *) echo 'Cannot interpret selected session bus owner status; refusing startup.' >&2; exit 1 ;;
esac
[ -x "$docker_binary" ] || { echo 'Docker CLI is not executable.' >&2; exit 1; }
case "$host_xauthority" in
    "$host_home"|"$host_home"/*)
        echo 'XAUTHORITY points inside the host HOME; refusing to read host-home credentials.' >&2
        exit 1 ;;
esac
if [ -n "$host_xauthority" ]; then
    [ -n "$host_runtime" ] || { echo 'XAUTHORITY requires a private-screen runtime directory.' >&2; exit 1; }
    runtime_real=$(readlink -f "$host_runtime") || { echo 'Invalid XDG_RUNTIME_DIR.' >&2; exit 1; }
    xauthority_real=$(readlink -f "$host_xauthority") || { echo 'Invalid XAUTHORITY path.' >&2; exit 1; }
    case "$xauthority_real" in
        "$runtime_real"/*) ;;
        *) echo 'XAUTHORITY must reside under XDG_RUNTIME_DIR; refusing other credential paths.' >&2; exit 1 ;;
    esac
    [ -f "$xauthority_real" ] && [ "$(stat -c %u "$xauthority_real")" = "$(id -u)" ] &&
        [ $((0$(stat -c %a "$xauthority_real") & 0077)) -eq 0 ] || {
            echo 'XAUTHORITY owner/mode is unsafe.' >&2; exit 1;
        }
    host_xauthority=$xauthority_real
fi
[ -d "$artifacts" ] || { echo "Missing snapshot artifacts: $artifacts" >&2; exit 1; }
worker_helper="$root/tools/gui/worker.sh"
[ -f "$worker_helper" ] && [ ! -L "$worker_helper" ] || {
    echo 'Unsafe or missing tools/gui/worker.sh helper.' >&2; exit 1;
}
helper_uid=$(stat -c %u "$worker_helper")
[ "$helper_uid" = "$(id -u)" ] || {
    echo 'worker.sh is not owned by the invoking user; refusing to use it.' >&2; exit 1;
}

for name in atokx3.so atok-worker atok-detail-viewer; do
    [ -f "$artifacts/$name" ] && [ ! -L "$artifacts/$name" ] || {
        echo "Missing or unsafe snapshot artifact: $name" >&2; exit 1;
    }
done
 [ -d "$worker_build" ] && [ ! -L "$worker_build" ] &&
    [ -f "$worker_build/atok-worker" ] && [ ! -L "$worker_build/atok-worker" ] || {
        echo 'Missing or unsafe artifact worker build directory.' >&2; exit 1;
    }
expected_addon=c8884cdaaaeff3aaf1a99dd0c5c1492e5b641df2455106c85c0e2ae68c8968aa
expected_worker=ce6e97a256cf405ddd265ddb271e342b1555237cb5c5be91da54017a65672b11
expected_viewer=da46500b750b563ab9361f3ea57252baabc663b74d30034c373f847fe96b8c8d
for pair in "atokx3.so:$expected_addon" "atok-worker:$expected_worker" "atok-detail-viewer:$expected_viewer"; do
    file=${pair%%:*}; hash=${pair#*:}
    actual=$(sha256sum "$artifacts/$file" | awk '{print $1}')
    [ "$actual" = "$hash" ] || { echo "Snapshot hash mismatch: $file" >&2; exit 1; }
done
[ -d "$artifacts/build64" ] && [ ! -L "$artifacts/build64" ] &&
    [ -f "$artifacts/build64/CMakeCache.txt" ] && [ ! -L "$artifacts/build64/CMakeCache.txt" ] &&
    grep -q '^ATOK_TEST_SCHEMA2_SPAN_OPT_IN:BOOL=ON$' "$artifacts/build64/CMakeCache.txt" || {
        echo 'Pinned legacy snapshot lacks its schema-2 compatibility build gate.' >&2; exit 1;
    }
worker_build_hash=$(sha256sum "$worker_build/atok-worker" | awk '{print $1}')
[ "$worker_build_hash" = "$expected_worker" ] || {
    echo 'Worker build artifact hash mismatch.' >&2; exit 1;
}

worker_pid=
worker_starttime=
fcitx_pid=
fcitx_starttime=
controller_name=
worker_name=
session=
cleanup_failed=0
cleanup() {
    original_status=$?
    # A second interrupt must not cut cleanup short.
    trap '' INT TERM HUP
    trap - EXIT
    stop_pid "$fcitx_pid" 'trial Fcitx' "$fcitx_starttime" || cleanup_failed=1
    if ! check_fcitx_conflict ''; then
        echo 'Unexpected Fcitx process or session-bus owner remains; it was left untouched.' >&2
        cleanup_failed=1
    fi
    # Let the controller perform its graceful worker.py cleanup first, then
    # independently address the exact inner-worker name in case that failed.
    stop_container "$controller_name" || :
    stop_pid "$worker_pid" 'worker controller client' "$worker_starttime" || cleanup_failed=1
    # Recheck after the controller CLI has exited: create may have completed
    # after the first absence query.
    stop_container "$controller_name" || :
    stop_container "$worker_name" || :
    # Require a short stable absence window after all creator processes have
    # been reaped. Re-stop an exact-name container if a create response lands
    # after the first stop, then make the final absence assertion.
    for absence_check in 1 2 3 4 5; do
        stop_container "$controller_name" || :
        stop_container "$worker_name" || :
        [ "$absence_check" -eq 5 ] || sleep 0.2
    done
    verify_container_absent "$worker_name" || :
    verify_container_absent "$controller_name" || :
    if [ "$cleanup_failed" -eq 0 ]; then
        printf 'Cleanup verified: trial Fcitx and both named worker containers are stopped.\n'
    else
        printf 'CLEANUP INCOMPLETE: process/container stop could not be verified; inspect %s/logs and exact names %s %s.\n' \
            "${session:-<no-session>}" "${worker_name:-<unset>}" "${controller_name:-<unset>}" >&2
        original_status=1
    fi
    [ -z "$session" ] || printf 'Private files retained for inspection: %s\n' "$session"
    exit "$original_status"
}
process_alive() {
    pid=$1
    [ -n "$pid" ] || return 1
    kill -0 "$pid" 2>/dev/null || return 1
    state=$(ps -o stat= -p "$pid" 2>/dev/null | tr -d ' ')
    case "$state" in ''|Z*|X*) return 1 ;; esac
    return 0
}
process_starttime() {
    pid=$1
    [ -r "/proc/$pid/stat" ] || return 1
    sed 's/^.*) //' "/proc/$pid/stat" | awk '{print $20}'
}
fcitx_process_pids() {
    if process_pids=$(/usr/bin/env -i PATH="$safe_path" "$pgrep_binary" \
        -u "$(id -u)" -x fcitx5 2>/dev/null); then
        printf '%s\n' "$process_pids"
        return 0
    else
        pgrep_status=$?
        [ "$pgrep_status" -eq 1 ] && return 0
        echo 'Cannot inspect same-UID fcitx5 processes.' >&2
        return 1
    fi
}
stop_pid() {
    pid=$1
    label=$2
    expected_starttime=${3:-}
    [ -n "$pid" ] || return 0
    if ! process_alive "$pid"; then
        wait "$pid" 2>/dev/null || :
        return 0
    fi
    if [ -n "$expected_starttime" ]; then
        current_starttime=$(process_starttime "$pid" 2>/dev/null || :)
        if [ "$current_starttime" != "$expected_starttime" ]; then
            if ! process_alive "$pid"; then wait "$pid" 2>/dev/null || :; return 0; fi
            echo "$label PID identity changed or is unavailable; refusing to signal PID $pid." >&2
            cleanup_failed=1
            return 1
        fi
    fi
    if process_alive "$pid"; then
        kill -TERM "$pid" 2>/dev/null || :
        deadline=$(( $(date +%s) + 5 ))
        while process_alive "$pid" && [ "$(date +%s)" -lt "$deadline" ]; do
            if [ -n "$expected_starttime" ]; then
                current_starttime=$(process_starttime "$pid" 2>/dev/null || :)
                if [ "$current_starttime" != "$expected_starttime" ]; then
                    if ! process_alive "$pid"; then wait "$pid" 2>/dev/null || :; return 0; fi
                    echo "$label PID identity changed while stopping; refusing further signals." >&2
                    cleanup_failed=1
                    return 1
                fi
            fi
            sleep 0.1
        done
        if process_alive "$pid"; then
            if [ -n "$expected_starttime" ]; then
                current_starttime=$(process_starttime "$pid" 2>/dev/null || :)
                if [ "$current_starttime" != "$expected_starttime" ]; then
                    if ! process_alive "$pid"; then wait "$pid" 2>/dev/null || :; return 0; fi
                    echo "$label PID identity changed before escalation; refusing SIGKILL." >&2
                    cleanup_failed=1
                    return 1
                fi
            fi
            kill -KILL "$pid" 2>/dev/null || :
        fi
    fi
    wait "$pid" 2>/dev/null || :
    if process_alive "$pid"; then
        echo "Could not stop $label (pid $pid)." >&2
        cleanup_failed=1
    fi
}
container_present() {
    name=$1
    [ -n "$name" ] || return 1
    names=$(timeout 8s /usr/bin/env -i PATH="$safe_path" HOME="${session:-/tmp}" \
        "$docker_binary" ps --all --format '{{.Names}}' 2>/dev/null) || return 2
    printf '%s\n' "$names" | grep -Fxq "$name"
}
container_state() {
    name=$1
    timeout 8s /usr/bin/env -i PATH="$safe_path" HOME="${session:-/tmp}" \
        "$docker_binary" inspect --format '{{.State.Status}}' "$name" 2>/dev/null
}
stop_container() {
    name=$1
    [ -n "$name" ] || return 0
    if container_present "$name"; then
        :
    else
        result=$?
        [ "$result" -eq 1 ] && return 0
        echo "Cannot query Docker for exact container $name." >&2
        cleanup_failed=1
        return 1
    fi
    state=$(container_state "$name" 2>/dev/null) || state=unknown
    case "$state" in
        running|restarting|paused)
            if ! timeout 15s /usr/bin/env -i PATH="$safe_path" HOME="${session:-/tmp}" \
                "$docker_binary" stop --time=8 "$name" >/dev/null 2>&1; then
                timeout 5s /usr/bin/env -i PATH="$safe_path" HOME="${session:-/tmp}" \
                    "$docker_binary" kill "$name" >/dev/null 2>&1 || :
            fi ;;
        created|exited|dead) ;;
        *)
            echo "Cannot inspect state of exact container $name." >&2
            cleanup_failed=1
            return 1 ;;
    esac
    state=$(container_state "$name" 2>/dev/null) || state=unknown
    case "$state" in
        created|exited|dead)
            timeout 8s /usr/bin/env -i PATH="$safe_path" HOME="${session:-/tmp}" \
                "$docker_binary" rm "$name" >/dev/null 2>&1 || : ;;
        running|restarting) ;;
        unknown)
            if container_present "$name"; then :
            else
                result=$?
                [ "$result" -eq 1 ] && return 0
                echo "Cannot re-query exact container $name after stop." >&2
                cleanup_failed=1
                return 1
            fi ;;
        *)
            echo "Cannot re-inspect exact container $name after stop." >&2
            cleanup_failed=1
            return 1 ;;
    esac
    deadline=$(( $(date +%s) + 20 ))
    while [ "$(date +%s)" -lt "$deadline" ]; do
        if container_present "$name"; then
            state=$(container_state "$name" 2>/dev/null) || state=unknown
            case "$state" in
                running|restarting|paused)
                    timeout 15s /usr/bin/env -i PATH="$safe_path" HOME="${session:-/tmp}" \
                        "$docker_binary" stop --time=8 "$name" >/dev/null 2>&1 || : ;;
                created|exited|dead)
                    timeout 8s /usr/bin/env -i PATH="$safe_path" HOME="${session:-/tmp}" \
                        "$docker_binary" rm "$name" >/dev/null 2>&1 || : ;;
                *)
                    echo "Cannot inspect exact container $name while awaiting removal." >&2
                    cleanup_failed=1
                    return 1 ;;
            esac
            sleep 0.2
        else
            result=$?
            [ "$result" -eq 1 ] && return 0
            sleep 0.2
        fi
    done
    state=$(container_state "$name" 2>/dev/null || printf unknown)
    echo "Container cleanup failed for $name (state=$state); not claiming success." >&2
    cleanup_failed=1
    return 1
}
verify_container_absent() {
    name=$1
    [ -n "$name" ] || return 0
    if container_present "$name"; then
        echo "Exact container $name is still present." >&2
        cleanup_failed=1
    else
        result=$?
        if [ "$result" -ne 1 ]; then
            echo "Docker state for exact container $name is unknown." >&2
            cleanup_failed=1
        fi
    fi
}
bus_service_pid() {
    owner_reply=$(/usr/bin/env -i PATH="$safe_path" "$busctl_binary" --address="$host_bus" call org.freedesktop.DBus \
        /org/freedesktop/DBus org.freedesktop.DBus GetNameOwner s org.fcitx.Fcitx5 2>/dev/null) || return 1
    owner=$(printf '%s\n' "$owner_reply" | sed -n 's/^s "\(.*\)"$/\1/p')
    [ -n "$owner" ] || return 1
    pid_reply=$(/usr/bin/env -i PATH="$safe_path" "$busctl_binary" --address="$host_bus" call org.freedesktop.DBus \
        /org/freedesktop/DBus org.freedesktop.DBus GetConnectionUnixProcessID s "$owner" 2>/dev/null) || return 1
    pid=$(printf '%s\n' "$pid_reply" | sed -n 's/^u \([0-9][0-9]*\)$/\1/p')
    case "$pid" in ''|*[!0-9]*) return 1 ;; esac
    printf '%s\n' "$pid"
}
session_bus_owner_pid() {
    owner_status=$(/usr/bin/env -i PATH="$safe_path" "$busctl_binary" --address="$host_bus" \
        call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus \
        NameHasOwner s org.fcitx.Fcitx5 2>/dev/null) || return 1
    case "$owner_status" in
        'b true') bus_service_pid ;;
        'b false') printf 'none\n' ;;
        *) return 1 ;;
    esac
}
check_fcitx_conflict() {
    expected_pid=$1
    observed_pids=$(fcitx_process_pids) || return 1
    if [ -n "$observed_pids" ] && [ "$observed_pids" != "$expected_pid" ]; then
        echo "Unexpected fcitx5 process detected (expected=${expected_pid:-none}, observed=$observed_pids)." >&2
        return 1
    fi
    owner_pid=$(session_bus_owner_pid) || {
        echo 'Cannot determine the selected session-bus Fcitx5 owner PID.' >&2
        return 1
    }
    if [ "$owner_pid" != none ] && [ "$owner_pid" != "$expected_pid" ]; then
        echo "Unexpected session-bus Fcitx5 owner (expected=${expected_pid:-none}, owner=$owner_pid)." >&2
        return 1
    fi
    return 0
}
mapped_addon_path() {
    pid=$1
    maps="/proc/$pid/maps"
    [ -r "$maps" ] || return 1
    paths=$(awk '
        $6 ~ /\/atokx3\.so/ {
            path=$6
            for (i=7; i<=NF; i++) path=path " " $i
            if (path ~ /\/atokx3\.so( \(deleted\))?$/) print path
        }' "$maps" | sort -u)
    [ "$(printf '%s\n' "$paths" | awk 'NF {n++} END {print n+0}')" -eq 1 ] || return 1
    printf '%s\n' "$paths"
}
verify_fcitx_identity() {
    pid=$1
    pids=$(fcitx_process_pids) || return 1
    [ "$pids" = "$pid" ] || return 1
    bus_pid=$(bus_service_pid) || return 1
    [ "$bus_pid" = "$pid" ] || return 1
    path=$(mapped_addon_path "$pid") || return 1
    [ "$path" = "$session/addon/atokx3.so" ] || return 1
    [ "$(readlink -f "$path")" = "$(readlink -f "$session/addon/atokx3.so")" ] || return 1
    [ "$(sha256sum "$path" | awk '{print $1}')" = "$expected_addon" ] || return 1
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP

scratch_root=/tmp/opencode
if [ -L "$scratch_root" ] || [ ! -d "$scratch_root" ] ||
   [ "$(stat -c '%u' "$scratch_root" 2>/dev/null)" != "$(id -u)" ] ||
   [ "$(stat -c '%a' "$scratch_root" 2>/dev/null)" != 700 ]; then
    echo '/tmp/opencode must exist as a non-symlink directory owned by this user with mode 0700.' >&2
    exit 1
fi
session=$(mktemp -d "$scratch_root/atok-gui-XXXXXXXX")
chmod 700 "$session"
mkdir -m 700 "$session/home" "$session/config" "$session/data" "$session/cache" \
    "$session/runtime" "$session/addon" "$session/system-addons" "$session/viewer" "$session/ipc" "$session/logs"
mkdir -m 700 "$session/data/addon" "$session/data/inputmethod"
cp "$artifacts/atokx3.so" "$session/addon/atokx3.so"
cp "$artifacts/atok-worker" "$session/viewer/atok-worker.snapshot"
cp "$artifacts/atok-detail-viewer" "$session/viewer/atok-detail-viewer"
chmod 700 "$session/viewer"
chmod 500 "$session/addon/atokx3.so" "$session/viewer/atok-worker.snapshot" "$session/viewer/atok-detail-viewer"
cp "$root/data/atokx3-addon.conf" "$session/data/addon/atokx3.conf"
cp "$root/data/atokx3-inputmethod.conf" "$session/data/inputmethod/atokx3.conf"
cat >"$session/config/profile" <<'EOF'
[Groups/0]
Name=ATOK private desktop trial
Default Layout=us
DefaultIM=atokx3

[Groups/0/Items/0]
Name=keyboard-us
Layout=

[Groups/0/Items/1]
Name=atokx3
Layout=

[GroupOrder]
0=ATOK private desktop trial
EOF

trial_nonce=$(od -An -N8 -tx1 /dev/urandom | tr -d ' \n')
controller_name="atok-gui-controller-$trial_nonce"
worker_name="atok-gui-worker-$trial_nonce"
# Defer signals until the controller child PID and starttime are both recorded.
worker_startup_signal=
trap 'worker_startup_signal=INT' INT
trap 'worker_startup_signal=TERM' TERM
trap 'worker_startup_signal=HUP' HUP
env -i PATH="$safe_path" HOME="$session/home" \
    ATOK_EXTERNAL_DIR="$external" ATOK_RUNTIME_DIR="${ATOK_RUNTIME_DIR:-$external/connector-runtime}" \
    ATOK_WORKER_BUILD_DIR="$worker_build" \
    ATOK_DOCKER_BIN="$docker_binary" \
    ATOK_GUI_WORKER_CONTROLLER_NAME="$controller_name" \
    ATOK_GUI_WORKER_CONTAINER_NAME="$worker_name" \
    ATOK_TEST_IMAGE=atok-x3-test:bookworm \
    sh "$worker_helper" "$session" >"$session/logs/worker-controller.log" 2>&1 &
worker_pid=$!
worker_starttime=$(process_starttime "$worker_pid" 2>/dev/null || :)
trap 'exit 130' INT
trap 'exit 143' TERM HUP
case "$worker_startup_signal" in
    INT) exit 130 ;;
    TERM|HUP) exit 143 ;;
esac
deadline=$(( $(date +%s) + 30 ))
while :; do
    if ! check_fcitx_conflict ''; then
        echo 'Unexpected Fcitx activity during worker startup; refusing to start the trial Fcitx.' >&2
        exit 1
    fi
    if ! process_alive "$worker_pid" || [ "$(date +%s)" -ge "$deadline" ]; then
        cat "$session/logs/worker-controller.log" >&2 || :
        echo 'Fresh Docker worker did not become ready.' >&2
        exit 1
    fi
    controller_state=$(container_state "$controller_name" 2>/dev/null || :)
    worker_state=$(container_state "$worker_name" 2>/dev/null || :)
    ready_line="READY socket=$session/ipc/worker.sock"
    if [ -S "$session/ipc/worker.sock" ] &&
       grep -Fq "$ready_line" "$session/logs/worker-controller.log" &&
       [ "$controller_state" = running ] && [ "$worker_state" = running ]; then
        socket_meta=$(stat -c '%u:%g:%a' "$session/ipc/worker.sock")
        [ "$socket_meta" = 1000:1000:700 ] || {
            echo "Unexpected worker socket ownership/mode: $socket_meta" >&2; exit 1;
        }
        break
    fi
    sleep 0.1
done

# Construct an allowlisted child environment. Inherited LD_*, ATOK save/diagnostic,
# Qt/Python plugin, and other host-specific variables are deliberately discarded.
# WAYLAND_DISPLAY is intentionally not passed: this runner does not claim native Wayland support.
system_addons=
index=0
for directory in /usr/lib/*/fcitx5 /usr/lib/fcitx5; do
    [ -d "$directory" ] || continue
    private_dir="$session/system-addons/$index"
    mkdir -m 700 "$private_dir"
    for plugin in "$directory"/*.so; do
        [ -f "$plugin" ] || continue
        [ "${plugin##*/}" = atokx3.so ] && continue
        ln -s "$plugin" "$private_dir/${plugin##*/}"
    done
    system_addons=${system_addons:+$system_addons:}$private_dir
    index=$((index + 1))
done
[ -n "$system_addons" ] || { echo 'Cannot locate packaged Fcitx5 addon libraries.' >&2; exit 1; }

# Recheck both the process table and shared bus immediately before Fcitx startup.
if /usr/bin/env -i PATH="$safe_path" "$pgrep_binary" -u "$(id -u)" -x fcitx5 >/dev/null 2>&1; then
    echo 'Fcitx5 appeared during setup. Refusing to start; existing process untouched.' >&2
    exit 1
else
    pgrep_status=$?
    [ "$pgrep_status" -eq 1 ] || {
        echo 'Cannot recheck same-UID fcitx5 processes.' >&2; exit 1;
    }
fi
bus_has_owner=$(/usr/bin/env -i PATH="$safe_path" "$busctl_binary" --address="$host_bus" call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus NameHasOwner s org.fcitx.Fcitx5 2>/dev/null) || {
    echo 'Cannot recheck the selected session bus.' >&2; exit 1;
}
case "$bus_has_owner" in
    'b true') echo 'An Fcitx5 bus owner appeared during setup; refusing to start.' >&2; exit 1 ;;
    'b false') ;;
    *) echo 'Cannot interpret selected session bus owner status; refusing startup.' >&2; exit 1 ;;
esac

set -- "PATH=$safe_path" "HOME=$session/home" "LANG=${LANG:-C.UTF-8}" \
    "XDG_CONFIG_HOME=$session/config" "XDG_DATA_HOME=$session/data" \
    "XDG_CACHE_HOME=$session/cache" "XDG_RUNTIME_DIR=$session/runtime" \
    "FCITX_CONFIG_HOME=$session/config" "FCITX_DATA_HOME=$session/data" \
    "FCITX_ADDON_DIRS=$session/addon:$system_addons" \
    "DBUS_SESSION_BUS_ADDRESS=$host_bus" \
    "ATOK_FCITX_ALLOW_ISOLATED=1" "ATOK_FCITX_SOCKET=$session/ipc/worker.sock" \
    "ATOK_AUX_SOCKET=$session/ipc/aux.sock" \
    "ATOK_FCITX_DETAIL_HELPER=$session/viewer/atok-detail-viewer" \
    "ATOK_TEST_SCHEMA2_SPAN_OPT_IN=1"
[ -z "$host_display" ] || set -- "$@" "DISPLAY=$host_display"
[ -z "$host_xauthority" ] || set -- "$@" "XAUTHORITY=$host_xauthority"
# Do not let a pending signal exit before $! is recorded. The temporary traps
# only remember the signal; cleanup can then target this exact child PID.
startup_signal=
trap 'startup_signal=INT' INT
trap 'startup_signal=TERM' TERM
trap 'startup_signal=HUP' HUP
env -i "$@" "$fcitx_binary" >"$session/logs/fcitx.log" 2>&1 &
fcitx_pid=$!
fcitx_starttime=$(process_starttime "$fcitx_pid" 2>/dev/null || :)
trap 'exit 130' INT
trap 'exit 143' TERM HUP
case "$startup_signal" in
    INT) exit 130 ;;
    TERM|HUP) exit 143 ;;
esac
deadline=$(( $(date +%s) + 25 ))
while :; do
    if ! process_alive "$fcitx_pid" || [ "$(date +%s)" -ge "$deadline" ]; then
        tail -n 80 "$session/logs/fcitx.log" >&2 2>/dev/null || :
        echo 'Fcitx did not become ready with verified addon mapping and bus ownership.' >&2
        exit 1
    fi
    if ! check_fcitx_conflict "$fcitx_pid"; then
        echo 'Fcitx process/session-bus ownership changed; failing closed.' >&2
        exit 1
    fi
    if verify_fcitx_identity "$fcitx_pid"; then break; fi
    sleep 0.1
done
printf 'Fcitx process, D-Bus owner PID, mapped addon path and file hash verified.\n'
printf 'This verifies process/addon loading only, not active IM selection, LE request handling, or native Wayland input. Logs: %s/logs\n' "$session"
while process_alive "$fcitx_pid" && process_alive "$worker_pid"; do
    if ! check_fcitx_conflict "$fcitx_pid" || ! verify_fcitx_identity "$fcitx_pid"; then
        echo 'Fcitx process/session-bus identity changed; failing closed.' >&2
        exit 1
    fi
    sleep 0.2
done
echo 'A trial process exited; stopping the other.' >&2
exit 1
