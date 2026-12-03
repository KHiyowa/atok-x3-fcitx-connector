#!/bin/sh
# Build the host Fcitx addon and native i386 worker in pinned, offline Docker images.
# The default images match the host Ubuntu release (26.04 or 26.10); explicit
# ATOK_*_IMAGE overrides are used unchanged. ATOK_BUNDLE_BUILD_DIR may point
# outside the repository to avoid implicit writes to build/.
# ATOK_BUILD_DETAIL_VIEWER=1 also builds the opt-in Qt6 detail viewer.
# ATOK_BUILD_DETAIL_LAYER_SHELL=1 (experimental, viewer required) additionally
# links the viewer to LayerShellQt and uses ATOK_DETAIL_LAYER_IMAGE.
# ATOK_BUILD_DETAIL_KWIN_PLACEMENT=1 (experimental) requires both of the above
# and adds the optional Qt6 DBus geometry receiver.
# ATOK_BUILD_TRACE_DETAIL=1 makes metadata-only detail-window/lifecycle diagnostics default-on.
set -eu
[ "$#" -le 2 ] || { echo 'Usage: sh tools/package/build-installer-bundle.sh [ATOKX3_DIR [ATOKX3UP2_DIR]]' >&2; exit 2; }
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
parent=$(dirname -- "$root")
atok=${1:-$parent/ATOKX3}
up2=${2:-$parent/atokx3up2}
atok=$(CDPATH= cd -- "$atok" && pwd)
up2=$(CDPATH= cd -- "$up2" && pwd)
case "$atok/" in "$root/"*) echo 'ATOKX3 must remain outside the repository' >&2; exit 1;; esac
case "$up2/" in "$root/"*) echo 'atokx3up2 must remain outside the repository' >&2; exit 1;; esac
[ "$(id -u)" = 1000 ] || { echo 'Build controller requires UID 1000' >&2; exit 1; }

build_arg=${ATOK_BUNDLE_BUILD_DIR:-$root/build}
case "$build_arg" in
    /*) ;;
    *) echo 'ATOK_BUNDLE_BUILD_DIR must be an absolute path' >&2; exit 2;;
esac
mkdir -p "$build_arg"
build=$(CDPATH= cd -- "$build_arg" && pwd)
[ -w "$build" ] || { echo "Build output directory is not writable: $build" >&2; exit 1; }
if [ "$build" = "$root" ] || [ "$build" = "$root/" ]; then
    echo 'Build output must not be the repository root' >&2
    exit 1
fi

# Match the default build images to the host Ubuntu release.  Building the
# 32-bit worker and the Qt viewer with 26.04 images on a 26.10 host produces a
# layer viewer whose Qt native-interface revision is fixed to the wrong Qt, so
# distinct tags keep 26.10 from silently using a 26.04 image.  The installer
# passes these explicitly; these are the standalone defaults.
host_version=$(sed -n 's/^VERSION_ID=//p' /etc/os-release 2>/dev/null | head -n 1 | tr -d '"')
case "$host_version" in
    26.10|26.10.*)
        default_test_image=atok-x3-test:2610
        default_fcitx_image=atok-x3-fcitx5:2610
        default_detail_image=atok-x3-fcitx5:detail-qt6-cjk-2610
        default_layer_image=atok-x3-fcitx5:detail-layer-qt6-2610
        ;;
    *)
        default_test_image=atok-x3-test:2604
        default_fcitx_image=atok-x3-fcitx5:resolute
        default_detail_image=atok-x3-fcitx5:detail-qt6-cjk
        default_layer_image=atok-x3-fcitx5:detail-layer-qt6
        ;;
esac
test_image=${ATOK_TEST_IMAGE:-$default_test_image}
fcitx_image=${ATOK_FCITX_TEST_IMAGE:-$default_fcitx_image}
detail_image=${ATOK_DETAIL_VIEWER_IMAGE:-$default_detail_image}
layer_image=${ATOK_DETAIL_LAYER_IMAGE:-$default_layer_image}
viewer_enabled=0
# Pin the option explicitly so a reused build directory cannot silently keep
# an older -DATOK_BUILD_DETAIL_VIEWER=ON cache when the viewer was not requested.
viewer_flag='-DATOK_BUILD_DETAIL_VIEWER=OFF'
layer_flag='-DATOK_DETAIL_LAYER_SHELL=OFF'
placement_flag='-DATOK_DETAIL_KWIN_PLACEMENT=OFF'
trace_detail_flag='-DATOK_FCITX_TRACE_DETAIL_DEFAULT=OFF'
worker_diag_env='ATOK_ELECTRONIC_DIAG_DEFAULT=0'
build_image=$fcitx_image
if [ "${ATOK_BUILD_DETAIL_VIEWER:-0}" = 1 ]; then
    viewer_enabled=1
    viewer_flag='-DATOK_BUILD_DETAIL_VIEWER=ON'
    build_image=$detail_image
fi
if [ "${ATOK_BUILD_DETAIL_LAYER_SHELL:-0}" = 1 ]; then
    [ "$viewer_enabled" = 1 ] || {
        echo 'ATOK_BUILD_DETAIL_LAYER_SHELL=1 requires ATOK_BUILD_DETAIL_VIEWER=1' >&2
        exit 2
    }
    layer_flag='-DATOK_DETAIL_LAYER_SHELL=ON'
    build_image=$layer_image
fi
if [ "${ATOK_BUILD_DETAIL_KWIN_PLACEMENT:-0}" = 1 ]; then
    [ "$viewer_enabled" = 1 ] && [ "${ATOK_BUILD_DETAIL_LAYER_SHELL:-0}" = 1 ] || {
        echo 'ATOK_BUILD_DETAIL_KWIN_PLACEMENT=1 requires ATOK_BUILD_DETAIL_VIEWER=1 and ATOK_BUILD_DETAIL_LAYER_SHELL=1' >&2
        exit 2
    }
    placement_flag='-DATOK_DETAIL_KWIN_PLACEMENT=ON'
fi
if [ "${ATOK_BUILD_TRACE_DETAIL:-0}" = 1 ]; then
    trace_detail_flag='-DATOK_FCITX_TRACE_DETAIL_DEFAULT=ON'
    # Match the addon trace in the native worker: the narrow electronic
    # dictionary diagnostics are compiled in without enabling broad IPC logs.
    worker_diag_env='ATOK_ELECTRONIC_DIAG_DEFAULT=1'
fi
docker image inspect "$test_image" >/dev/null
docker image inspect "$build_image" >/dev/null

# Keep the container layout stable while allowing the caller to keep all build
# outputs outside the repository. The nested mount hides the repo's build/.
build_mount=
if [ "$build" != "$root/build" ]; then
    build_mount="type=bind,source=$build,target=/work/build"
fi

docker_run() {
    image=$1
    tmp_size=$2
    command=$3
    shift 3
    set -- --rm --pull=never --network=none --read-only --cap-drop=ALL \
        --security-opt=no-new-privileges --user=1000:1000 \
        --tmpfs="/tmp:rw,exec,nosuid,nodev,size=$tmp_size,uid=1000,gid=1000" \
        --mount "type=bind,source=$root,target=/work" \
        --mount "type=bind,source=$atok,target=/assets/ATOKX3,readonly" "$@"
    if [ -n "$build_mount" ]; then
        set -- "$@" --mount "$build_mount"
    fi
    docker run "$@" --workdir /work "$image" sh -c "$command"
}

docker_run "$test_image" 384m "python3 tools/package/extract_iiimf_source.py /assets/ATOKX3/src/IIIMF/iiimf-trunk_r3104-js3.src.tar.gz /tmp/iiimf && $worker_diag_env IIIMF_SOURCE_DIR=/tmp/iiimf/trunk ATOK_WORKER_BUILD_DIR=/work/build/worker sh tools/build_worker.sh && IIIMF_SOURCE_DIR=/tmp/iiimf/trunk ATOK_PROPERTYAUX_BUILD_DIR=/work/build/installer-propertyaux sh tools/build_propertyaux.sh" --env PYTHONDONTWRITEBYTECODE=1

configure='cmake -S /work -B /work/build/fcitx5 -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DFCITX_INSTALL_USE_FCITX_SYS_PATHS=ON -DBUILD_TESTING=OFF'
configure="$configure $viewer_flag $layer_flag $placement_flag $trace_detail_flag"
docker_run "$build_image" 512m "$configure"
docker_run "$build_image" 512m 'cmake --build /work/build/fcitx5 -j2'

if [ "$viewer_enabled" = 1 ]; then
    printf 'PASS built addon, native worker and Qt6 detail viewer (%s) in %s (no host packages or settings changed).\n' "$build_image" "$build"
    if [ "${ATOK_BUILD_DETAIL_LAYER_SHELL:-0}" = 1 ]; then
        printf 'NOTE: the experimental viewer links LayerShellQt and requires the target runtime library and a compositor advertising zwlr_layer_shell_v1; without the protocol it shows no window instead of falling back to an xdg-toplevel.\n'
    fi
    if [ "${ATOK_BUILD_DETAIL_KWIN_PLACEMENT:-0}" = 1 ]; then
        printf 'NOTE: adjacent placement adds a Qt6 DBus runtime dependency (libQt6DBus6); the viewer manages its temporary KWin script automatically in this feature build (set ATOK_DETAIL_KWIN_AUTOSTART=0 for manual probe mode).\n'
    fi
    printf 'NOTE: a 64-bit x86-64 Qt6 Widgets runtime alone does not guarantee the Wayland platform plugin or Japanese fonts; verify those separately on the target desktop.\n'
else
    printf 'PASS built addon and native worker in %s (no host packages or settings changed).\n' "$build"
fi
