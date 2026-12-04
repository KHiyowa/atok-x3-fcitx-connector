#!/bin/sh
# Install the ATOK X3 Fcitx5 connector on Kubuntu / Ubuntu 26.04 or 26.10 (amd64).
#
# Default use is read-only: --plan only prints the required packages, the
# pinned legacy PangoX source, and the exact work sequence.  --apply is the
# only mode that writes to the host, and it requires root plus two explicit
# interactive confirmations.  It never edits Fcitx profiles, input-method
# selections, Wayland/X11 settings, per-user dictionaries, or the private
# ATOK store.
#
# The legacy libpangox-1.0.so.0 soname no longer exists in 26.04.  The public
# Debian package is downloaded from archive.debian.org, checked against the
# same pinned SHA256 as tools/docker/propertyaux/Dockerfile, extracted under
# the existing dedicated /legacy prefix, and registered through
# /etc/ld.so.conf.d/00-legacy-pangox.conf.  Existing matching files are reused;
# any non-matching or unsafe existing path aborts before the first write.
set -eu

OS_RELEASE=/etc/os-release

PROGRAM=${0##*/}
SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
REPO_ROOT=$(CDPATH= cd -- "$SCRIPT_DIR/../.." && pwd -P)
BUILD_SCRIPT=$REPO_ROOT/tools/package/build-installer-bundle.sh
INSTALL_SCRIPT=$REPO_ROOT/tools/package/install_system.py

PANGOX_URL=https://archive.debian.org/debian/pool/main/p/pangox-compat/libpangox-1.0-0_0.0.2-5.1_i386.deb
PANGOX_DEB_NAME=libpangox-1.0-0_0.0.2-5.1_i386.deb
PANGOX_SHA256=0a7c9c4bbe54086ea1d2091673ddad06516a1cc61608f42e69abbc0d93914598
PANGOX_ROOT=/legacy
PANGOX_LIBDIR=$PANGOX_ROOT/usr/lib/i386-linux-gnu
PANGOX_REAL_NAME=libpangox-1.0.so.0.0.0
PANGOX_SONAME=libpangox-1.0.so.0
PANGOX_REAL=$PANGOX_LIBDIR/$PANGOX_REAL_NAME
PANGOX_LIB=$PANGOX_LIBDIR/$PANGOX_SONAME
PANGOX_CONF=/etc/ld.so.conf.d/00-legacy-pangox.conf

# ATOK-compatible 64-bit host packages.  fcitx5-config-qt is the 26.04
# package that provides the configtool UI; the historical fcitx5-configtool
# package name is not available in 26.04.
HOST_PACKAGES='fcitx5 fcitx5-config-qt fcitx5-frontend-gtk3 fcitx5-frontend-gtk4 fcitx5-frontend-qt5 fcitx5-frontend-qt6'
VIEWER_PACKAGES='libqt6core6t64 libqt6gui6 libqt6widgets6 libqt6dbus6 liblayershellqtinterface6 qt6-qpa-plugins qt6-wayland ffmpeg fonts-noto-cjk'
TOOL_PACKAGES='ca-certificates curl'
I386_PACKAGES='libc6:i386 libgtk2.0-0t64:i386 libpango-1.0-0:i386 libpangoxft-1.0-0:i386 libx11-6:i386 libglib2.0-0t64:i386 libstdc++6:i386 libgcc-s1:i386'

ASSETS_ROOT=${ATOK_ASSETS_ROOT:-$(dirname -- "$REPO_ROOT")}
# A build directory is an exclusive output: it must not exist yet.  Keeping a
# deterministic default makes the reviewed path obvious while the preflight
# refuses to reuse or overwrite an earlier build.
BUILD_DIR=${ATOK_BUNDLE_BUILD_DIR:-$REPO_ROOT/build/kubuntu-2604-install}
PROPERTYAUX_BRIDGE=${ATOK_PROPERTYAUX_BRIDGE:-$BUILD_DIR/installer-propertyaux}
BUILD_USER=${ATOK_BUILD_USER:-${SUDO_USER:-}}
# The reviewed default installs the full detail-window profile: Qt6 viewer,
# LayerShellQt, and the KWin adjacent-placement receiver.  Explicit --with-*
# options and ATOK_WITH_*=1 select a lower profile; explicit --without-* and
# ATOK_WITH_*=0 opt out of that level and its dependents.
WITH_DETAIL_VIEWER=1
WITH_LAYER_SHELL=1
WITH_KWIN_PLACEMENT=1
DETAIL_LAYER_IMAGE=${ATOK_DETAIL_LAYER_IMAGE:-}
DETAIL_VIEWER_IMAGE=${ATOK_DETAIL_VIEWER_IMAGE:-}
TEST_IMAGE=${ATOK_TEST_IMAGE:-}
FCITX_TEST_IMAGE=${ATOK_FCITX_TEST_IMAGE:-}

MODE=
TEMP_DIR=

usage()
{
    cat <<EOF
Usage: sh $PROGRAM --plan
       sudo sh $PROGRAM --apply [--without-kwin-placement]

  --plan                 Read-only plan: dependencies, pinned PangoX source,
                         hash, paths, and the work sequence.  No writes.
  --apply                Install OS packages, the legacy PangoX runtime, build
                         the bundle, run the installer dry-run, then apply only
                         after a second explicit confirmation.  Requires root.
  --with-detail-viewer   Select the viewer-only profile (LayerShellQt and KWin
                         placement off).  The default profile enables all three.
  --with-layer-shell     Select the viewer + LayerShellQt profile (KWin
                         placement off; implies the viewer).
  --with-kwin-placement  Select the viewer + LayerShellQt + KWin placement
                         profile.  This is the default.
  --without-detail-viewer
                         Disable the detail viewer and every dependent feature.
  --without-layer-shell  Keep the viewer but disable LayerShellQt and KWin
                         placement.
  --without-kwin-placement
                         Keep the viewer and LayerShellQt but disable KWin
                         placement (for compositors without org.kde.KWin).
  -h, --help             Show this help.

Environment:
  ATOK_ASSETS_ROOT       Parent directory holding ATOKX3/ and atokx3up2/
                         (default: the repository's parent directory).
  ATOK_BUNDLE_BUILD_DIR  Absolute, not-yet-existing build-output directory
                         (default: <repository>/build/kubuntu-2604-install).
                         Apply refuses to reuse or overwrite an existing path.
  ATOK_PROPERTYAUX_BRIDGE Prepared PropertyAux bridge directory (default:
                         <ATOK_BUNDLE_BUILD_DIR>/installer-propertyaux).
  ATOK_BUILD_USER        UID 1000 user that runs the Docker bundle build when
                         --apply is started through sudo (default: SUDO_USER).
  ATOK_WITH_DETAIL_VIEWER=1|0   Same as --with/--without-detail-viewer.
  ATOK_WITH_LAYER_SHELL=1|0     Same as --with/--without-layer-shell.
  ATOK_WITH_KWIN_PLACEMENT=1|0  Same as --with/--without-kwin-placement.
                         With none of the three set, all features are enabled.
                         An explicit 1 selects the matching --with-* profile;
                         for example ATOK_WITH_DETAIL_VIEWER=1 alone selects the
                         viewer-only profile.  An explicit 0 disables that level
                         and its dependents.
  ATOK_TEST_IMAGE, ATOK_FCITX_TEST_IMAGE, ATOK_DETAIL_VIEWER_IMAGE,
  ATOK_DETAIL_LAYER_IMAGE   Docker image overrides forwarded to the builder.

The default viewer uses LayerShellQt and KWin placement.  A compositor that
does not advertise zwlr_layer_shell_v1, or lacks the org.kde.KWin DBus
interface, makes the layer-shell viewer fail closed (no detail window) rather
than fall back to an xdg-toplevel.  Choose --without-kwin-placement or
--without-layer-shell when the target compositor does not provide them.

The installer never changes Fcitx input-method selection, ~/.config/fcitx5,
~/.local/share/fcitx5, user dictionaries, or the vendor private store.  Do not
run --apply against a host or VM until its dry-run plan has been reviewed.
EOF
}

fail()
{
    printf 'ERROR: %s\n' "$*" >&2
    exit 1
}

canonical_path()
{
    command -v realpath >/dev/null 2>&1 ||
        fail 'realpath is required to normalize install paths'
    realpath -m -- "$1"
}

path_within_or_equal()
{
    case "$1/" in
        "$2/"*) return 0;;
        *) return 1;;
    esac
}

paths_overlap()
{
    path_within_or_equal "$1" "$2" || path_within_or_equal "$2" "$1"
}

# Normalize exactly the two product directories (not the whole assets parent),
# reject duplicate product trees, and require a brand-new build output path.
# The assets parent is commonly the repository's parent, so it must remain
# legal to place the build directory beside those products.
validate_build_paths()
{
    case "$ASSETS_ROOT" in
        /*) ;;
        *) fail 'ATOK_ASSETS_ROOT must be an absolute path';;
    esac
    case "$BUILD_DIR" in
        /*) ;;
        *) fail 'ATOK_BUNDLE_BUILD_DIR must be an absolute path';;
    esac
    atok_path=$(canonical_path "$ASSETS_ROOT/ATOKX3")
    up2_path=$(canonical_path "$ASSETS_ROOT/atokx3up2")
    build_path=$(canonical_path "$BUILD_DIR")
    repo_path=$(canonical_path "$REPO_ROOT")
    [ "$atok_path" != "$up2_path" ] ||
        fail 'ATOKX3 and atokx3up2 resolve to the same product directory; duplicate assets are not allowed'
    if paths_overlap "$atok_path" "$up2_path"; then
        fail "the two product directories must not overlap: $atok_path / $up2_path"
    fi
    for product_path in "$atok_path" "$up2_path"; do
        if paths_overlap "$repo_path" "$product_path"; then
            fail "product assets must remain outside the repository: $product_path"
        fi
        if paths_overlap "$build_path" "$product_path"; then
            fail "the build output must not overlap a product directory: $build_path / $product_path"
        fi
    done
    if [ -e "$BUILD_DIR" ] || [ -L "$BUILD_DIR" ]; then
        fail "the build output must be a new, not-yet-existing directory; choose another ATOK_BUNDLE_BUILD_DIR: $BUILD_DIR"
    fi
}

cleanup()
{
    if [ -n "$TEMP_DIR" ] && [ -d "$TEMP_DIR" ]; then
        rm -rf -- "$TEMP_DIR"
    fi
}
trap cleanup EXIT HUP INT TERM

os_field()
{
    sed -n "s/^$1=//p" "$OS_RELEASE" 2>/dev/null | head -n 1 | tr -d '"'
}

# Default build images follow the host Ubuntu release.  The 32-bit worker,
# the Fcitx addon and the Qt viewer/layer images must be built for the same
# release as the target so a 26.04 image is not silently used on 26.10 (the
# Qt native-interface revision differs there).  Explicit ATOK_*_IMAGE values
# remain authoritative.  Unknown hosts fall back to the 26.04 names; --apply
# still refuses them in require_os().
select_default_images()
{
    case "$(os_field VERSION_ID)" in
        26.10|26.10.*)
            default_test_image=atok-x3-test:2610
            default_base_image=atok-x3-fcitx5:2610
            default_viewer_image=atok-x3-fcitx5:detail-qt6-cjk-2610
            default_layer_image=atok-x3-fcitx5:detail-layer-qt6-2610
            ;;
        26.04|26.04.*)
            default_test_image=atok-x3-test:2604
            default_base_image=atok-x3-fcitx5:resolute
            default_viewer_image=atok-x3-fcitx5:detail-qt6-cjk
            default_layer_image=atok-x3-fcitx5:detail-layer-qt6
            ;;
        *)
            default_test_image=atok-x3-test:2604
            default_base_image=atok-x3-fcitx5:resolute
            default_viewer_image=atok-x3-fcitx5:detail-qt6-cjk
            default_layer_image=atok-x3-fcitx5:detail-layer-qt6
            ;;
    esac
}

resolve_images()
{
    select_default_images
    [ -n "$TEST_IMAGE" ] || TEST_IMAGE=$default_test_image
    [ -n "$FCITX_TEST_IMAGE" ] || FCITX_TEST_IMAGE=$default_base_image
    [ -n "$DETAIL_VIEWER_IMAGE" ] || DETAIL_VIEWER_IMAGE=$default_viewer_image
    [ -n "$DETAIL_LAYER_IMAGE" ] || DETAIL_LAYER_IMAGE=$default_layer_image
}

host_status()
{
    os_id=$(os_field ID)
    os_version=$(os_field VERSION_ID)
    os_name=$(os_field PRETTY_NAME)
    machine=$(uname -m 2>/dev/null || printf 'unknown')
    dpkg_arch=$(dpkg --print-architecture 2>/dev/null || printf 'unknown')
    foreign=$(dpkg --print-foreign-architectures 2>/dev/null || true)
    printf 'Host OS: %s (ID=%s VERSION_ID=%s)\n' "${os_name:-unknown}" "${os_id:-unknown}" "${os_version:-unknown}"
    printf 'Host architecture: kernel=%s dpkg=%s\n' "$machine" "$dpkg_arch"
    case "$foreign" in
        *i386*) printf 'i386 foreign architecture: enabled\n';;
        *) printf 'i386 foreign architecture: not enabled (apply will add it)\n';;
    esac
    if [ -f /lib/ld-linux.so.2 ] || [ -f /lib32/ld-linux.so.2 ] || [ -f /lib/i386-linux-gnu/ld-linux.so.2 ]; then
        printf '32-bit ELF loader: present\n'
    else
        printf '32-bit ELF loader: missing (i386 libc6 will provide it)\n'
    fi
    if [ -f "$PANGOX_LIBDIR/libpangox-1.0.so.0" ] || [ -L "$PANGOX_LIBDIR/libpangox-1.0.so.0" ]; then
        printf 'Legacy PangoX in %s: present (will be verified before reuse)\n' "$PANGOX_LIBDIR"
    else
        printf 'Legacy PangoX in %s: absent (will be staged from the pinned deb)\n' "$PANGOX_LIBDIR"
    fi
    if [ -e "$PANGOX_CONF" ] || [ -L "$PANGOX_CONF" ]; then
        printf 'Legacy linker config %s: present (will be verified before reuse)\n' "$PANGOX_CONF"
    else
        printf 'Legacy linker config %s: absent (apply may create it)\n' "$PANGOX_CONF"
    fi
    if command -v docker >/dev/null 2>&1; then
        printf 'Docker CLI: %s\n' "$(command -v docker)"
    else
        printf 'Docker CLI: missing (required to build the bundle)\n'
    fi
    if [ -d "$ASSETS_ROOT/ATOKX3" ] && [ -d "$ASSETS_ROOT/atokx3up2" ]; then
        printf 'External ATOK assets: present under %s\n' "$ASSETS_ROOT"
    else
        printf 'External ATOK assets: missing under %s (set ATOK_ASSETS_ROOT)\n' "$ASSETS_ROOT"
    fi
    printf 'Detail profile: viewer=%s layer-shell=%s kwin-placement=%s\n' \
        "$WITH_DETAIL_VIEWER" "$WITH_LAYER_SHELL" "$WITH_KWIN_PLACEMENT"
    resolve_images
    printf 'Build images (host-matched; explicit ATOK_*_IMAGE wins):\n'
    printf '  worker/build controller: %s\n' "$TEST_IMAGE"
    printf '  Fcitx addon: %s\n' "$FCITX_TEST_IMAGE"
    printf '  detail viewer: %s\n' "$DETAIL_VIEWER_IMAGE"
    printf '  layer/KWin: %s\n' "$DETAIL_LAYER_IMAGE"
    printf 'Build output directory: %s (must not exist yet)\n' "$BUILD_DIR"
}

print_package_list()
{
    printf '  %s\n' $HOST_PACKAGES
    printf '  %s\n' $VIEWER_PACKAGES
    printf '  %s\n' $TOOL_PACKAGES
    printf 'i386 runtime packages:\n'
    printf '  %s\n' $I386_PACKAGES
}

print_plan()
{
    validate_build_paths
    host_status
    cat <<EOF

Kubuntu 26.04/26.10 ATOK X3 installer plan (read-only; dry-run; no changes made)

Required host packages:
EOF
    print_package_list
    cat <<EOF

Legacy PangoX source (public Debian package, same pin as tools/docker/propertyaux/Dockerfile):
  URL: $PANGOX_URL
  Debian file: $PANGOX_DEB_NAME
  SHA256: $PANGOX_SHA256
  Staged files (exactly 2; the rest of the Debian package stays in the temporary extraction):
    $PANGOX_REAL
    $PANGOX_LIB -> $PANGOX_REAL_NAME
  Linker configuration: $PANGOX_CONF
  Existing matching files are reused.  A different file, symlink, owner, or
  permission at either destination makes the apply stop before the first write.

Bundle paths:
  build script: $BUILD_SCRIPT
  installer: $INSTALL_SCRIPT
  external assets: $ASSETS_ROOT
  product directories (normalized): $ASSETS_ROOT/ATOKX3 and $ASSETS_ROOT/atokx3up2
  build output (new directory): $BUILD_DIR
  PropertyAux bridge: $PROPERTYAUX_BRIDGE
  detail viewer: $( [ "$WITH_DETAIL_VIEWER" = 1 ] && printf 'requested' || printf 'disabled (--without-detail-viewer / ATOK_WITH_DETAIL_VIEWER=0)' )
  layer shell: $( [ "$WITH_LAYER_SHELL" = 1 ] && printf 'requested (runtime liblayershellqtinterface6)' || printf 'disabled (--without-layer-shell / ATOK_WITH_LAYER_SHELL=0)' )
  KWin placement: $( [ "$WITH_KWIN_PLACEMENT" = 1 ] && printf 'requested (Qt6 DBus runtime)' || printf 'disabled (--without-kwin-placement / ATOK_WITH_KWIN_PLACEMENT=0)' )
  builder environment: ATOK_BUILD_DETAIL_VIEWER=$WITH_DETAIL_VIEWER ATOK_BUILD_DETAIL_LAYER_SHELL=$WITH_LAYER_SHELL ATOK_BUILD_DETAIL_KWIN_PLACEMENT=$WITH_KWIN_PLACEMENT

Detail window compositor requirements:
  The default profile builds the viewer with LayerShellQt and KWin placement.
  The layer-shell viewer requires a compositor that advertises
  zwlr_layer_shell_v1 and the runtime libLayerShellQtInterface.so.6.  If the
  protocol is unavailable it fails closed and shows no detail window instead
  of falling back to an xdg-toplevel.  KWin placement additionally requires
  the org.kde.KWin DBus interface.  Use --without-kwin-placement or
  --without-layer-shell for a compositor that does not provide them.

Docker build dependency (pre-build; --apply never builds images itself):
  Selected for this host (VERSION_ID=${os_version:-unknown}):
    worker/build controller: $TEST_IMAGE
    Fcitx addon: $FCITX_TEST_IMAGE
    detail viewer: $DETAIL_VIEWER_IMAGE
    layer/KWin: $DETAIL_LAYER_IMAGE
  Defaults follow the host Ubuntu release.  A missing host-matched image is
  an error; a 26.04 image is never silently used on 26.10.
  The default viewer + layer-shell + KWin profile inspects the worker and
  layer/KWin images; the layer/KWin image includes the viewer and is built
  from the addon image.  The separate detail viewer image is used only by the
  viewer-only profile.  Prepare the host-matched images for the profile you
  select.
  Prepare the 26.04 (resolute) images with:
    docker build --build-arg BASE_IMAGE=ubuntu:26.04 -t atok-x3-test:2604 tools/docker
    docker build --build-arg BASE_IMAGE=ubuntu:26.04 -t atok-x3-fcitx5:resolute tools/docker/fcitx5
    docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:resolute -f tools/docker/Dockerfile.detail --target development -t atok-x3-fcitx5:detail-qt6-cjk tools/docker
    docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:resolute -f tools/docker/Dockerfile.detail --target passive-development -t atok-x3-fcitx5:detail-layer-qt6 tools/docker
  Prepare the 26.10 images with:
    docker build --build-arg BASE_IMAGE=ubuntu:26.10 -t atok-x3-test:2610 tools/docker
    docker build --build-arg BASE_IMAGE=ubuntu:26.10 -t atok-x3-fcitx5:2610 tools/docker/fcitx5
    docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:2610 -f tools/docker/Dockerfile.detail --target development -t atok-x3-fcitx5:detail-qt6-cjk-2610 tools/docker
    docker build --build-arg BASE_IMAGE=atok-x3-fcitx5:2610 -f tools/docker/Dockerfile.detail --target passive-development -t atok-x3-fcitx5:detail-layer-qt6-2610 tools/docker
  The 32-bit worker and PropertyAux bridge use the host-matched worker image;
  the 64-bit addon/viewer/layer use the matching Ubuntu 26.04/26.10 images.
  Override names with ATOK_TEST_IMAGE, ATOK_FCITX_TEST_IMAGE,
  ATOK_DETAIL_VIEWER_IMAGE, and ATOK_DETAIL_LAYER_IMAGE.  Explicit overrides
  are used unchanged.  --plan does not contact Docker.

Work sequence for --apply (root required; two explicit confirmations):
  1. Validate amd64 Ubuntu/Kubuntu 26.04 or 26.10, the external read-only ATOK assets,
     a UID 1000 build user, Docker access, a new build output directory, and
     conflicting legacy PangoX paths.
  2. Build the addon, native worker, PropertyAux bridge$( [ "$WITH_DETAIL_VIEWER" = 1 ] && printf ', and Qt6 detail viewer' )$( [ "$WITH_LAYER_SHELL" = 1 ] && printf ' (LayerShellQt)' )$( [ "$WITH_KWIN_PLACEMENT" = 1 ] && printf ' (KWin placement)' ) with
     the existing tools/package/build-installer-bundle.sh (Docker, no host
     package writes).
  3. Install only the listed packages with apt-get --no-install-recommends,
     enabling the i386 foreign architecture when needed.
  4. Download $PANGOX_DEB_NAME, verify the pinned SHA256, inspect the two
     target paths under $PANGOX_LIBDIR, then place only the library and its
     soname symlink.  The Debian documentation tree is not installed.
     Reuse exact matches; otherwise stop safely.
  5. Create or verify $PANGOX_CONF, run ldconfig, and require the
     installer's unchanged dependency preflight to succeed.
  6. Run tools/package/install_system.py without --apply and display its
     dry-run file plan.  Fcitx input-method selection stays per-user.
  7. After a second explicit confirmation, rerun it with --apply.  It refuses
     to overwrite existing paths and writes no user data or Fcitx settings.

Review notes:
  - fcitx5-config-qt is the configtool package in 26.04; fcitx5-configtool is
    not an Ubuntu 26.04 package name and is not passed to apt.
  - The Qt viewer needs the listed x86-64 Qt6 Widgets runtime and QPA plugins;
    audio playback needs /usr/bin/ffplay from ffmpeg.
  - --plan does not run apt, curl, Docker, ldconfig, or either installer.
EOF
}

# Select a consistent detail-window profile.  Every profile keeps the
# dependency order viewer -> layer-shell -> KWin placement.
select_detail_profile()
{
    case "$1" in
        none)
            WITH_DETAIL_VIEWER=0
            WITH_LAYER_SHELL=0
            WITH_KWIN_PLACEMENT=0
            ;;
        viewer)
            WITH_DETAIL_VIEWER=1
            WITH_LAYER_SHELL=0
            WITH_KWIN_PLACEMENT=0
            ;;
        layer)
            WITH_DETAIL_VIEWER=1
            WITH_LAYER_SHELL=1
            WITH_KWIN_PLACEMENT=0
            ;;
        all)
            WITH_DETAIL_VIEWER=1
            WITH_LAYER_SHELL=1
            WITH_KWIN_PLACEMENT=1
            ;;
        *)
            fail "internal error: unknown detail profile '$1'"
            ;;
    esac
}

# ATOK_WITH_*=1 behaves exactly like the matching --with-* option: it selects
# that profile rather than merely adding one feature to the default.  An
# explicit 0 disables that level and every dependent level.  The command-line
# flags parsed afterwards take precedence over the environment.
apply_env_detail_profile()
{
    detail_env=${ATOK_WITH_DETAIL_VIEWER-}
    layer_env=${ATOK_WITH_LAYER_SHELL-}
    kwin_env=${ATOK_WITH_KWIN_PLACEMENT-}
    for flag_value in "$detail_env" "$layer_env" "$kwin_env"; do
        case "$flag_value" in
            ''|0|1) ;;
            *) fail "detail profile environment switches must be 0 or 1 (received: $flag_value)";;
        esac
    done
    if [ "$kwin_env" = 1 ]; then
        select_detail_profile all
    elif [ "$layer_env" = 1 ]; then
        select_detail_profile layer
    elif [ "$detail_env" = 1 ]; then
        select_detail_profile viewer
    fi
    # Explicit opt-outs win over explicit enables within the environment.
    if [ "$detail_env" = 0 ]; then
        select_detail_profile none
    elif [ "$layer_env" = 0 ]; then
        select_detail_profile viewer
    elif [ "$kwin_env" = 0 ]; then
        select_detail_profile layer
    fi
}

parse_args()
{
    apply_env_detail_profile
    while [ "$#" -gt 0 ]; do
        case "$1" in
            --plan)
                [ -z "$MODE" ] || fail 'choose exactly one of --plan or --apply'
                MODE=plan
                ;;
            --apply)
                [ -z "$MODE" ] || fail 'choose exactly one of --plan or --apply'
                MODE=apply
                ;;
            --with-detail-viewer)
                select_detail_profile viewer
                ;;
            --with-layer-shell)
                select_detail_profile layer
                ;;
            --with-kwin-placement)
                select_detail_profile all
                ;;
            --without-detail-viewer)
                select_detail_profile none
                ;;
            --without-layer-shell)
                select_detail_profile viewer
                ;;
            --without-kwin-placement)
                select_detail_profile layer
                ;;
            -h|--help)
                usage
                exit 0
                ;;
            *)
                printf 'ERROR: unknown option: %s\n' "$1" >&2
                usage >&2
                exit 2
                ;;
        esac
        shift
    done
    [ -n "$MODE" ] || { usage >&2; exit 2; }
    for flag_value in "$WITH_DETAIL_VIEWER" "$WITH_LAYER_SHELL" "$WITH_KWIN_PLACEMENT"; do
        case "$flag_value" in
            0|1) ;;
            *) fail "detail profile environment switches must be 0 or 1 (received: $flag_value)";;
        esac
    done
    # Profiles are already consistent; keep the implication explicit so a
    # future profile cannot accidentally enable a dependent level alone.
    if [ "$WITH_LAYER_SHELL" = 1 ] || [ "$WITH_KWIN_PLACEMENT" = 1 ]; then
        WITH_DETAIL_VIEWER=1
    fi
    if [ "$WITH_KWIN_PLACEMENT" = 1 ]; then
        WITH_LAYER_SHELL=1
    fi
}

require_root()
{
    [ "$(id -u)" = 0 ] || fail "--apply requires root; review --plan first, then run: sudo sh $PROGRAM --apply"
}

require_os()
{
    [ -r "$OS_RELEASE" ] || fail "$OS_RELEASE is unreadable; this installer supports Kubuntu/Ubuntu 26.04 and 26.10 amd64 only"
    os_id=$(os_field ID)
    os_version=$(os_field VERSION_ID)
    [ "$os_id" = ubuntu ] || [ "$os_id" = kubuntu ] || fail "unsupported distribution ID '$os_id'; Kubuntu/Ubuntu 26.04 or 26.10 is required"
    case "$os_version" in
        26.04|26.04.*|26.10|26.10.*) ;;
        *) fail "unsupported VERSION_ID '$os_version'; Kubuntu/Ubuntu 26.04 or 26.10 is required";;
    esac
    [ "$(uname -m)" = x86_64 ] || fail 'only amd64/x86_64 is supported'
    [ "$(dpkg --print-architecture 2>/dev/null)" = amd64 ] || fail 'dpkg primary architecture must be amd64'
}

require_commands()
{
    # curl is deliberately not required here: it is installed by the package
    # step on minimal images, so checking it before apt would be a deadlock.
    for command_name in apt-get dpkg dpkg-deb sha256sum python3 runuser docker mktemp cmp realpath; do
        command -v "$command_name" >/dev/null 2>&1 || fail "required command not found: $command_name"
    done
}

require_assets()
{
    validate_build_paths
    for product_dir in ATOKX3 atokx3up2; do
        path=$ASSETS_ROOT/$product_dir
        [ -d "$path" ] || fail "missing external product directory: $path (set ATOK_ASSETS_ROOT)"
        [ ! -L "$path" ] || fail "product directory must not be a symlink: $path"
        [ -r "$path" ] || fail "product directory is not readable: $path"
    done
    [ -f "$ASSETS_ROOT/ATOKX3/bin/deb/ATOK/atokx_20.0-3.0.0_i386.deb" ] ||
        fail 'the ATOK base Debian data package is missing under ATOKX3'
    [ -f "$ASSETS_ROOT/atokx3up2/bin/ATOK/atokxup-20.0-3.0.0.i386.tar.gz" ] ||
        fail 'the ATOK update archive is missing under atokx3up2'
    [ -f "$BUILD_SCRIPT" ] || fail "bundle build script is missing: $BUILD_SCRIPT"
    [ -f "$INSTALL_SCRIPT" ] || fail "installer is missing: $INSTALL_SCRIPT"
}

require_build_user()
{
    [ -n "$BUILD_USER" ] || fail 'cannot determine the UID 1000 build user; set ATOK_BUILD_USER (for example ATOK_BUILD_USER=alice)'
    [ "$BUILD_USER" != root ] || fail 'the Docker bundle build must run as a UID 1000 user; set ATOK_BUILD_USER'
    build_uid=$(id -u "$BUILD_USER" 2>/dev/null || true)
    [ "$build_uid" = 1000 ] || fail "build user '$BUILD_USER' must have UID 1000 (build-installer-bundle.sh requirement)"
    runuser -u "$BUILD_USER" -- docker info >/dev/null 2>&1 ||
        fail "Docker is not accessible to build user '$BUILD_USER'"
    build_parent=$(dirname -- "$BUILD_DIR")
    [ -d "$build_parent" ] ||
        fail "the parent of the new build directory must already exist: $build_parent"
    runuser -u "$BUILD_USER" -- test -w "$build_parent" ||
        fail "build user '$BUILD_USER' cannot create the new build directory under $build_parent"
    case "$PROPERTYAUX_BRIDGE" in
        /*) ;;
        *) fail 'ATOK_PROPERTYAUX_BRIDGE must be an absolute path';;
    esac
}

check_installer_dry_run_paths()
{
    [ ! -e /var/lib/atokx3-fcitx/manifest.json ] && [ ! -L /var/lib/atokx3-fcitx/manifest.json ] ||
        fail 'an ATOK Fcitx installer manifest already exists; upgrades are not implemented'
}

confirm()
{
    [ -r /dev/tty ] || fail 'explicit confirmation requires a terminal; --apply is intentionally non-interactive-proof'
    printf '%s [y/N] ' "$1" >&2
    IFS= read -r answer < /dev/tty || return 1
    case "$answer" in
        y|Y|yes|YES) return 0;;
        *) return 1;;
    esac
}

install_packages()
{
    printf 'INFO: installing 64-bit and i386 runtime packages (no recommends)\n'
    export DEBIAN_FRONTEND=noninteractive
    if ! dpkg --print-foreign-architectures | grep -qx 'i386'; then
        dpkg --add-architecture i386
    fi
    apt-get update
    # shellcheck disable=SC2086
    apt-get install -y --no-install-recommends $HOST_PACKAGES $VIEWER_PACKAGES $TOOL_PACKAGES $I386_PACKAGES
}

require_layer_runtime()
{
    [ "$WITH_LAYER_SHELL" = 1 ] || return 0
    ldconfig -p | grep -F 'libLayerShellQtInterface.so.6' >/dev/null ||
        fail 'the layer-shell viewer runtime is missing; install liblayershellqtinterface6'
    printf 'PASS: layer-shell runtime libLayerShellQtInterface.so.6 is available\n'
}

build_bundle()
{
    [ ! -e "$BUILD_DIR" ] && [ ! -L "$BUILD_DIR" ] ||
        fail "the build output must remain a new directory until the build starts: $BUILD_DIR"
    # Resolve again so a direct call cannot pass an empty image name.  Explicit
    # ATOK_*_IMAGE overrides are preserved by resolve_images().
    resolve_images
    # Atomically claim the new destination as the UID-1000 builder.  This
    # closes the preflight/build race and prevents accidentally adopting a
    # path created by another process after confirmation.
    runuser -u "$BUILD_USER" -- mkdir -- "$BUILD_DIR" ||
        fail "could not exclusively create the new build directory: $BUILD_DIR"
    printf 'INFO: building the bundle as %s with worker=%s addon=%s viewer=%s layer=%s\n' \
        "$BUILD_USER" "$TEST_IMAGE" "$FCITX_TEST_IMAGE" "$DETAIL_VIEWER_IMAGE" "$DETAIL_LAYER_IMAGE"
    set -- \
        "ATOK_BUNDLE_BUILD_DIR=$BUILD_DIR" \
        "ATOK_BUILD_DETAIL_VIEWER=$WITH_DETAIL_VIEWER" \
        "ATOK_BUILD_DETAIL_LAYER_SHELL=$WITH_LAYER_SHELL" \
        "ATOK_BUILD_DETAIL_KWIN_PLACEMENT=$WITH_KWIN_PLACEMENT" \
        "ATOK_TEST_IMAGE=$TEST_IMAGE" \
        "ATOK_FCITX_TEST_IMAGE=$FCITX_TEST_IMAGE" \
        "ATOK_DETAIL_VIEWER_IMAGE=$DETAIL_VIEWER_IMAGE" \
        "ATOK_DETAIL_LAYER_IMAGE=$DETAIL_LAYER_IMAGE"
    runuser -u "$BUILD_USER" -- env "$@" \
        sh "$BUILD_SCRIPT" "$ASSETS_ROOT/ATOKX3" "$ASSETS_ROOT/atokx3up2"
    [ -f "$BUILD_DIR/fcitx5/atokx3.so" ] || fail "bundle build did not produce $BUILD_DIR/fcitx5/atokx3.so"
    [ -x "$BUILD_DIR/worker/atok-worker" ] || fail "bundle build did not produce $BUILD_DIR/worker/atok-worker"
    [ -d "$PROPERTYAUX_BRIDGE" ] || fail "bundle build did not produce the PropertyAux bridge: $PROPERTYAUX_BRIDGE"
}

# Check only the dedicated prefixes and the two files used by the real
# environment: the versioned library and its soname symlink.  The Debian
# documentation tree is deliberately not copied under /legacy.
check_pango_parent_dirs()
{
    for pango_dir in "$PANGOX_ROOT" "$PANGOX_ROOT/usr" "$PANGOX_ROOT/usr/lib" "$PANGOX_LIBDIR"; do
        if [ -e "$pango_dir" ] || [ -L "$pango_dir" ]; then
            [ -d "$pango_dir" ] && [ ! -L "$pango_dir" ] ||
                fail "$pango_dir must be a real directory, not a symlink"
            [ "$(stat -c '%u' "$pango_dir")" = 0 ] ||
                fail "$pango_dir is not root-owned"
            dir_mode=$(stat -c '%a' "$pango_dir")
            [ $((0$dir_mode & 022)) -eq 0 ] ||
                fail "$pango_dir is group/world writable"
        fi
    done
}

# All legacy-PangoX checks run before the first write.  The caller sets
# pango_need_conf=1 when the linker configuration is absent.
check_pango_destination()
{
    source_root=$1
    extracted_real=$source_root/usr/lib/i386-linux-gnu/$PANGOX_REAL_NAME
    extracted_link=$source_root/usr/lib/i386-linux-gnu/$PANGOX_SONAME
    [ -f "$extracted_real" ] && [ ! -L "$extracted_real" ] ||
        fail 'the downloaded package does not contain the expected PangoX library'
    [ -L "$extracted_link" ] && [ "$(readlink "$extracted_link")" = "$PANGOX_REAL_NAME" ] ||
        fail 'the downloaded package does not contain the expected PangoX soname symlink'
    check_pango_parent_dirs

    if [ -e "$PANGOX_REAL" ] || [ -L "$PANGOX_REAL" ]; then
        [ -f "$PANGOX_REAL" ] && [ ! -L "$PANGOX_REAL" ] &&
            cmp -s -- "$extracted_real" "$PANGOX_REAL" ||
            fail "existing legacy PangoX library differs: $PANGOX_REAL (no files were written)"
        [ "$(stat -c '%u' "$PANGOX_REAL")" = 0 ] ||
            fail "existing legacy PangoX library is not root-owned: $PANGOX_REAL"
        real_mode=$(stat -c '%a' "$PANGOX_REAL")
        [ $((0$real_mode & 022)) -eq 0 ] ||
            fail "existing legacy PangoX library is group/world writable: $PANGOX_REAL"
    fi
    if [ -e "$PANGOX_LIB" ] || [ -L "$PANGOX_LIB" ]; then
        [ -L "$PANGOX_LIB" ] && [ "$(readlink "$PANGOX_LIB")" = "$PANGOX_REAL_NAME" ] ||
            fail "existing legacy PangoX soname is not the expected symlink: $PANGOX_LIB (no files were written)"
    fi

    if [ -e "$PANGOX_CONF" ] || [ -L "$PANGOX_CONF" ]; then
        [ ! -L "$PANGOX_CONF" ] && [ -f "$PANGOX_CONF" ] ||
            fail "existing linker configuration is not a regular file: $PANGOX_CONF"
        [ "$(cat "$PANGOX_CONF")" = "$PANGOX_LIBDIR" ] ||
            fail "existing linker configuration differs; refusing to overwrite: $PANGOX_CONF"
        [ "$(stat -c '%u' "$PANGOX_CONF")" = 0 ] ||
            fail "existing linker configuration is not root-owned: $PANGOX_CONF"
        conf_mode=$(stat -c '%a' "$PANGOX_CONF")
        [ $((0$conf_mode & 022)) -eq 0 ] ||
            fail "existing linker configuration is group/world writable: $PANGOX_CONF"
        pango_need_conf=0
    else
        [ -d /etc/ld.so.conf.d ] && [ ! -L /etc/ld.so.conf.d ] ||
            fail '/etc/ld.so.conf.d is missing or is not a real directory'
        pango_need_conf=1
    fi
}

install_pango()
{
    command -v curl >/dev/null 2>&1 ||
        fail 'curl is required to fetch the pinned legacy PangoX package'
    command -v ldconfig >/dev/null 2>&1 ||
        fail 'ldconfig is required to register the legacy PangoX library'
    printf 'INFO: fetching %s and verifying the pinned SHA256\n' "$PANGOX_DEB_NAME"
    TEMP_DIR=$(mktemp -d "${TMPDIR:-/tmp}/atok-pangox.XXXXXX")
    deb=$TEMP_DIR/$PANGOX_DEB_NAME
    curl -fL --proto '=https' --tlsv1.2 --retry 3 --max-time 120 -o "$deb" "$PANGOX_URL"
    printf '%s  %s\n' "$PANGOX_SHA256" "$deb" | sha256sum -c -
    mkdir "$TEMP_DIR/extracted"
    dpkg-deb -x "$deb" "$TEMP_DIR/extracted"

    pango_need_conf=0
    check_pango_destination "$TEMP_DIR/extracted"
    if [ "$pango_need_conf" = 1 ]; then
        [ ! -L "$PANGOX_CONF" ] && [ ! -e "$PANGOX_CONF" ] ||
            fail "linker configuration appeared during preflight; refusing to overwrite: $PANGOX_CONF"
    fi

    printf 'INFO: staging only the legacy PangoX library and soname under %s\n' "$PANGOX_LIBDIR"
    for pango_dir in "$PANGOX_ROOT" "$PANGOX_ROOT/usr" "$PANGOX_ROOT/usr/lib" "$PANGOX_LIBDIR"; do
        if [ ! -d "$pango_dir" ]; then
            mkdir -- "$pango_dir"
            chmod 0755 "$pango_dir"
        fi
    done
    if [ ! -e "$PANGOX_REAL" ]; then
        cp -p -- "$TEMP_DIR/extracted/usr/lib/i386-linux-gnu/$PANGOX_REAL_NAME" "$PANGOX_REAL"
        chmod 0644 "$PANGOX_REAL"
    fi
    if [ ! -L "$PANGOX_LIB" ]; then
        ln -s -- "$PANGOX_REAL_NAME" "$PANGOX_LIB"
    fi
    [ -f "$PANGOX_REAL" ] && [ ! -L "$PANGOX_REAL" ] &&
        [ -L "$PANGOX_LIB" ] && [ "$(readlink "$PANGOX_LIB")" = "$PANGOX_REAL_NAME" ] ||
        fail "legacy PangoX staging did not produce the expected two files under $PANGOX_LIBDIR"

    conf_temp=$TEMP_DIR/00-legacy-pangox.conf
    printf '%s\n' "$PANGOX_LIBDIR" > "$conf_temp"
    if [ "$pango_need_conf" = 1 ]; then
        # mv -n never replaces a file that appeared after the preflight.
        mv -n -- "$conf_temp" "$PANGOX_CONF"
        [ "$(cat "$PANGOX_CONF")" = "$PANGOX_LIBDIR" ] ||
            fail "could not create or verify $PANGOX_CONF without overwriting an existing file"
        chmod 0644 "$PANGOX_CONF"
    fi
    [ ! -L "$PANGOX_CONF" ] && [ -f "$PANGOX_CONF" ] &&
        [ "$(cat "$PANGOX_CONF")" = "$PANGOX_LIBDIR" ] ||
        fail "legacy linker configuration disappeared or changed during install: $PANGOX_CONF"

    ldconfig
    ldconfig -p | grep -F 'libpangox-1.0.so.0' | grep -F '/legacy/usr/lib/i386-linux-gnu' >/dev/null ||
        fail 'ldconfig does not resolve the legacy PangoX library from /legacy'
    printf 'PASS: legacy PangoX library and soname are registered at %s\n' "$PANGOX_CONF"
}

run_installer()
{
    apply_flag=$1
    # Build a positional-argument list without eval so spaces in every path
    # remain a single argument.
    set -- --assets-root "$ASSETS_ROOT" --with-gtk2 \
        --propertyaux-bridge "$PROPERTYAUX_BRIDGE" --build-dir "$BUILD_DIR"
    if [ "$apply_flag" = 1 ]; then
        set -- "$@" --apply
    fi
    python3 "$INSTALL_SCRIPT" "$@"
}

apply_install()
{
    require_root
    require_os
    require_commands
    require_assets
    require_build_user
    check_installer_dry_run_paths
    host_status
    cat <<EOF

The following changes will be made:
  - Docker bundle build as $BUILD_USER into a new directory:
    $BUILD_DIR (viewer=$WITH_DETAIL_VIEWER layer=$WITH_LAYER_SHELL kwin=$WITH_KWIN_PLACEMENT).
  - apt-get install of the listed amd64/i386 packages with --no-install-recommends.
  - Place only the legacy PangoX library and soname under $PANGOX_LIBDIR,
    plus $PANGOX_CONF; any mismatch stops before writing.
  - install_system.py dry-run, then a second confirmation before / writes.

The detail profile is viewer=$WITH_DETAIL_VIEWER layer=$WITH_LAYER_SHELL kwin=$WITH_KWIN_PLACEMENT.
The default layer-shell viewer fails closed (no detail window) if the compositor
does not advertise zwlr_layer_shell_v1; KWin placement also needs the
org.kde.KWin DBus interface.  Use --without-kwin-placement or
--without-layer-shell for other compositors.

Fcitx input-method selection, ~/.config/fcitx5, ~/.local/share/fcitx5,
user dictionaries, and the vendor private store are not changed.
EOF
    confirm 'Proceed with the bundle build and OS dependency installation?' ||
        fail 'aborted by user; no APT, /legacy, or system payload changes were made'

    build_bundle
    install_packages
    require_layer_runtime
    install_pango

    printf '\nINFO: running the installer dry-run (no system files written)\n'
    run_installer 0

    printf '\nINFO: review the dry-run above.  No system payload has been applied yet.\n'
    confirm 'Apply the reviewed installer plan to the system root /?' ||
        fail 'aborted after dependency preparation; the ATOK system payload was NOT applied (APT packages, bundle output, and /legacy were left in place for review)'

    run_installer 1
    cat <<EOF

PASS: ATOK X3 Fcitx connector installation completed.
Verify without removing anything:
  sudo python3 $INSTALL_SCRIPT --uninstall
Roll back only through the matching installer:
  sudo python3 $INSTALL_SCRIPT --uninstall --apply
Fcitx input-method selection and user dictionaries remain per-user and were not changed.
EOF
}

if [ "${ATOK_INSTALLER_TEST_LIBRARY:-0}" != 1 ]; then
    parse_args "$@"
    case "$MODE" in
        plan)
            print_plan
            ;;
        apply)
            apply_install
            ;;
    esac
fi
