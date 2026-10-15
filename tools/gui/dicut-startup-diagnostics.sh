#!/bin/bash
set -u
strace_bin=$1
shift
product=/opt/atokx3/lib/client/xaux/DicUTAux
"$strace_bin" "$@" &
trace_pid=$!
seen=''
window_seen=0
declare -A last_window
terminate_requested=0
terminate() {
    terminate_requested=1
    [ -z "$seen" ] || kill -TERM "$seen" 2>/dev/null || :
}
trap terminate TERM INT
while kill -0 "$trace_pid" 2>/dev/null; do
    trace_state=$(awk '/^State:/ {print $2}' "/proc/$trace_pid/status" 2>/dev/null || :)
    [ "$trace_state" = Z ] && break
    pid=''
    for proc in /proc/[0-9]*; do
        p=${proc##*/}
        if [ "$p" = "$$" ] || [ "$p" = "$trace_pid" ]; then continue; fi
        exe=$(readlink "$proc/exe" 2>/dev/null || :)
        [ "$exe" = "$product" ] && { pid=$p; break; }
    done
    if [ -n "$pid" ] && [ "$pid" != "$seen" ]; then
        seen=$pid
        printf 'DICUT_DIAG event=process_start pid=%s\n' "$pid" >&2
    fi
    if [ -n "$pid" ]; then
        while read -r id _; do
            case "$id" in 0x[0-9a-fA-F]*) ;; *) continue;; esac
            metadata=$(xprop -id "$id" WM_CLASS _NET_WM_PID 2>/dev/null || :)
            class=$(printf '%s\n' "$metadata" | sed -n 's/^WM_CLASS[^=]*= //p')
            winpid=$(printf '%s\n' "$metadata" | sed -n 's/^_NET_WM_PID(CARDINAL) = \([0-9]*\)$/\1/p')
            case "$class" in *DicUTAux*) ;; *) continue;; esac
            [ -z "$winpid" ] || [ "$winpid" = "$pid" ] || continue
            info=$(xwininfo -id "$id" 2>/dev/null || :)
            state=$(printf '%s\n' "$info" | sed -n 's/^  Map State: *//p')
            geom=$(printf '%s\n' "$info" | awk '/Absolute upper-left X:/ {x=$NF} /Absolute upper-left Y:/ {y=$NF} /Width:/ {w=$NF} /Height:/ {h=$NF} END {if (x!="" && y!="" && w!="" && h!="") printf "%sx%s%+d%+d",w,h,x,y}')
            rootinfo=$(xwininfo -root 2>/dev/null || :)
            rootgeom=$(printf '%s\n' "$rootinfo" | awk '/Width:/ {w=$NF} /Height:/ {h=$NF} END {if (w!="" && h!="") printf "%sx%s",w,h}')
            window_seen=1
            value="${state:-unknown}|${geom:-unknown}|${rootgeom:-unknown}"
            if [ "${last_window[$id]-}" != "$value" ]; then
                last_window[$id]=$value
                printf 'DICUT_DIAG event=window pid=%s id=%s map_state=%s geometry=%s root_geometry=%s class=DicUTAux\n' "$pid" "$id" "${state:-unknown}" "${geom:-unknown}" "${rootgeom:-unknown}" >&2
            fi
        done < <(xwininfo -root -tree 2>/dev/null)
    fi
    sleep 0.25
done
wait "$trace_pid"
status=$?
if [ "$window_seen" -eq 0 ]; then printf 'DICUT_DIAG event=no_window reason=window_not_observed\n' >&2; fi
if [ -n "$seen" ]; then printf 'DICUT_DIAG event=process_exit pid=%s exit_status=%s\n' "$seen" "$status" >&2; else printf 'DICUT_DIAG event=process_exit pid=unknown exit_status=%s\n' "$status" >&2; fi
printf 'DICUT_DIAG event=observer_end reason=product_exit window_seen=%s\n' "$window_seen" >&2
exit "$status"
