#!/usr/bin/env python3
"""Build an isolated ATOK runtime tree from externally extracted product assets.

This is a staging/validation tool, not a host installer. It never invokes the
vendor installer, package manager, or Fcitx registration and refuses an
existing destination.
"""
import argparse
import hashlib
import json
import os
import pathlib
import shutil
import stat
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
OVERLAY = ("atokx3core.so", "atokx3de.so")
RUNTIME_DIRS = ("lib/server", "share")
HELP_SOURCE = ("doc",)
HELP_ENTRY = "help/main.html"
HELP_OPENER_SOURCE = ROOT / "tools/package/help_opener.py"


def checked_executable_artifact(value, label):
    """Resolve an optional built helper without accepting symlinked paths."""
    if value is None:
        return None
    requested = value.expanduser()
    absolute = pathlib.Path(os.path.abspath(requested))
    for component in (absolute, *absolute.parents):
        if component.is_symlink():
            raise ValueError(f"{label} path contains a symlink: {component}")
    artifact = requested.resolve(strict=True)
    info = artifact.stat()
    if not stat.S_ISREG(info.st_mode):
        raise ValueError(f"{label} must be a regular file: {artifact}")
    if not info.st_mode & 0o111:
        raise ValueError(f"{label} must be executable: {artifact}")
    return artifact


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def require_addon_help_path(addon, lib_dir):
    """Ensure the actual addon has the same fixed opener path as this stage."""
    expected = (str(pathlib.PurePosixPath(lib_dir) /
                    "atokx3/atokx3-help-opener")).encode("ascii")
    if expected not in addon.read_bytes():
        raise ValueError("Fcitx addon does not embed the configured staged help opener path; "
                         "rebuild the addon for this LIBDIR before staging Help")


def no_symlinks(path):
    if path.is_symlink():
        raise ValueError(f"symlink is not allowed in staged product paths: {path}")
    if path.is_dir():
        for entry in path.iterdir():
            no_symlinks(entry)


def validate_doc_tree(path):
    """Reject unsafe objects in external product documentation before copying."""
    for item in (path, *path.rglob("*")):
        info = item.lstat()
        if stat.S_ISLNK(info.st_mode) or info.st_uid not in (0, os.getuid()) or info.st_mode & 0o022:
            raise ValueError(f"product help tree has unsafe ownership or permissions: {item}")
        if stat.S_ISDIR(info.st_mode):
            continue
        if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
            raise ValueError(f"product help tree contains a special or hardlinked file: {item}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("external", type=pathlib.Path, help="external investigation tree")
    parser.add_argument("destination", type=pathlib.Path, help="new isolated staging root")
    parser.add_argument("--addon", type=pathlib.Path,
                        default=ROOT / "build/fcitx5/atokx3.so",
                        help="built 64-bit Fcitx addon module")
    parser.add_argument("--worker", type=pathlib.Path,
                        default=ROOT / "build/worker/atok-worker",
                        help="built native 32-bit worker")
    parser.add_argument("--fcitx-addon-dir", default="/usr/lib/fcitx5",
                        help="absolute Fcitx addon library directory")
    parser.add_argument("--fcitx-data-dir", default="/usr/share/fcitx5",
                        help="absolute Fcitx metadata directory")
    parser.add_argument("--lib-dir", default="/usr/lib",
                        help="absolute architecture-specific system library directory")
    parser.add_argument("--data-dir", default="/usr/share",
                        help="absolute system data directory")
    parser.add_argument("--with-gtk2", action="store_true",
                        help="include the GTK2 PropertyAux GUI and standalone launcher")
    parser.add_argument("--propertyaux-bridge", type=pathlib.Path,
                        help="external directory containing the three built PropertyAux bridge files")
    parser.add_argument("--detail-viewer", type=pathlib.Path,
                        help="optional built Qt detail viewer helper installed under LIBDIR/atokx3")
    parser.add_argument("--with-help", action="store_true",
                        help="include the external product doc/help tree and the installed help opener")
    parser.add_argument("--dry-run", action="store_true", help="validate sources and print planned stage paths only")
    args = parser.parse_args()
    external = args.external.expanduser().resolve(strict=True)
    destination_arg = args.destination.expanduser()
    if destination_arg.is_symlink():
        raise ValueError("staging destination must not be a symlink")
    destination = destination_arg.resolve()
    if external == ROOT or ROOT in external.parents:
        raise ValueError("product assets must remain outside the source repository")
    if destination == ROOT or ROOT in destination.parents:
        raise ValueError("staging destination must remain outside the source repository")
    if destination == external or destination in external.parents or external in destination.parents:
        raise ValueError("staging destination must not overlap original product assets")
    for name in ("root", "update"):
        product = (external / name).resolve(strict=True)
        if destination == product or destination in product.parents or product in destination.parents:
            raise ValueError(f"staging destination overlaps {name} product tree")
    if destination.exists():
        raise ValueError("destination must not exist; refusing to overwrite staged/user files")

    if args.addon.expanduser().is_symlink():
        raise ValueError(f"built addon must not be a symlink: {args.addon}")
    addon = args.addon.expanduser().resolve(strict=True)
    if not addon.is_file():
        raise ValueError(f"built addon must be a regular file: {addon}")
    if args.worker.expanduser().is_symlink():
        raise ValueError(f"native worker must not be a symlink: {args.worker}")
    worker = args.worker.expanduser().resolve(strict=True)
    if not worker.is_file():
        raise ValueError(f"native worker must be a regular file: {worker}")
    detail_viewer = checked_executable_artifact(args.detail_viewer, "detail viewer")
    for value, label in ((args.fcitx_addon_dir, "Fcitx addon directory"),
                         (args.fcitx_data_dir, "Fcitx data directory"),
                         (args.lib_dir, "system library directory"),
                         (args.data_dir, "system data directory")):
        if not pathlib.Path(value).is_absolute() or ".." in pathlib.Path(value).parts:
            raise ValueError(f"{label} must be an absolute normalized path")
    base_opt = external / "root/opt/atokx3"
    base_etc = external / "root/etc/opt/atokx3"
    le = external / "root/usr/lib/iiim/le/atokx3/atokx3.so"
    update_server = external / "update/opt/atokx3/lib/server"
    for required in (base_opt, base_etc, le, update_server):
        if not required.exists():
            raise ValueError(f"required extracted asset is missing: {required}")
    for relative in RUNTIME_DIRS:
        no_symlinks(base_opt / relative)
    client_tree = base_opt / "lib/client"
    if args.with_gtk2:
        if args.propertyaux_bridge is None:
            raise ValueError("--with-gtk2 requires --propertyaux-bridge DIR")
        for name in ("PropertyAux", "DicUTAux"):
            if not client_tree.is_dir() or not (client_tree / "xaux" / name).is_file():
                raise ValueError(f"GTK2 product GUI is missing: {client_tree / 'xaux' / name}")
        no_symlinks(client_tree)
        bridge_arg = args.propertyaux_bridge.expanduser()
        for component in (bridge_arg.absolute(), *bridge_arg.absolute().parents):
            if component.is_symlink():
                raise ValueError(f"PropertyAux bridge path contains a symlink: {component}")
        bridge = bridge_arg.resolve(strict=True)
        if not bridge.is_dir():
            raise ValueError(f"PropertyAux bridge is not a directory: {bridge}")
        bridge_names = ("propertyaux-launcher", "libiiimcf.so.3", "libiiimp.so.1")
        for name in bridge_names:
            item = bridge / name
            if item.is_symlink() or not item.is_file():
                raise ValueError(f"required regular PropertyAux bridge artifact missing or unsafe: {item}")
    elif args.propertyaux_bridge is not None:
        raise ValueError("--propertyaux-bridge requires --with-gtk2")
    no_symlinks(base_etc)
    no_symlinks(le)
    no_symlinks(update_server)

    help_tree = None
    if args.with_help:
        help_tree = base_opt.joinpath(*HELP_SOURCE)
        if help_tree.is_symlink() or not help_tree.is_dir():
            raise ValueError(f"product help tree is missing or unsafe: {help_tree}")
        entry = help_tree / HELP_ENTRY
        license_page = help_tree / "information" / "license.html"
        if entry.is_symlink() or not entry.is_file() or not stat.S_ISREG(entry.stat().st_mode):
            raise ValueError(f"product help entry page is missing or unsafe: {entry}")
        if license_page.is_symlink() or not license_page.is_file() or not stat.S_ISREG(license_page.stat().st_mode):
            raise ValueError(f"product help information page is missing or unsafe: {license_page}")
        validate_doc_tree(help_tree)
        if HELP_OPENER_SOURCE.is_symlink() or not HELP_OPENER_SOURCE.is_file():
            raise ValueError(f"help opener source is missing or unsafe: {HELP_OPENER_SOURCE}")
        require_addon_help_path(addon, args.lib_dir)

    server = base_opt / "lib/server"
    for name in OVERLAY:
        if not (server / name).is_file() or not (update_server / name).is_file():
            raise ValueError(f"base/update library pair missing: {name}")

    if args.dry_run:
        print(f"DRY-RUN: would create new isolated stage {destination}")
        for relative in RUNTIME_DIRS:
            count = sum(1 for path in (base_opt / relative).rglob("*") if path.is_file())
            print(f"DRY-RUN: copy {base_opt / relative} -> {destination / 'opt/atokx3' / relative} ({count} files)")
        print(f"DRY-RUN: copy {base_etc} -> {destination / 'etc/opt/atokx3'}")
        print(f"DRY-RUN: copy {le} -> {destination / 'usr/lib/iiim/le/atokx3/atokx3.so'}")
        for name in OVERLAY:
            print(f"DRY-RUN: overlay {update_server / name} -> {destination / 'opt/atokx3/lib/server' / name}")
        print(f"DRY-RUN: install {addon} -> {destination / args.fcitx_addon_dir.lstrip('/') / 'atokx3.so'}")
        print(f"DRY-RUN: install Fcitx metadata under {destination / args.fcitx_data_dir.lstrip('/')}/ and kana XKB under {destination / args.data_dir.lstrip('/')}/atokx3/")
        print(f"DRY-RUN: install {worker} -> {destination / args.lib_dir.lstrip('/') / 'atokx3/atok-worker'}")
        if detail_viewer is not None:
            print(f"DRY-RUN: install {detail_viewer} -> "
                  f"{destination / args.lib_dir.lstrip('/') / 'atokx3/atok-detail-viewer'}")
        if args.with_gtk2:
            print(f"DRY-RUN: copy {client_tree} -> {destination / 'opt/atokx3/lib/client'} (PropertyAux and DicUTAux)")
            print(f"DRY-RUN: install GTK2 PropertyAux/DicUT bridge and standalone launcher under {destination / args.lib_dir.lstrip('/') / 'atokx3'}")
        if help_tree is not None:
            count = sum(1 for path in help_tree.rglob("*") if path.is_file())
            print(f"DRY-RUN: publish {help_tree} -> {destination / 'usr/share/doc/atokx3'} ({count} files)")
            print(f"DRY-RUN: install {HELP_OPENER_SOURCE} -> "
                  f"{destination / args.lib_dir.lstrip('/') / 'atokx3/atokx3-help-opener'}")
        print("DRY-RUN: Qt settings broker/client assets are not part of this package")
        print("DRY-RUN: no files written; no host path, package database, or Fcitx configuration accessed")
        return

    destination.mkdir(parents=True)
    try:
        staged_opt = destination / "opt/atokx3"
        for relative in RUNTIME_DIRS:
            shutil.copytree(base_opt / relative, staged_opt / relative, symlinks=False)
        shutil.copytree(base_etc, destination / "etc/opt/atokx3", symlinks=False)
        le_target = destination / "usr/lib/iiim/le/atokx3/atokx3.so"
        le_target.parent.mkdir(parents=True)
        shutil.copy2(le, le_target, follow_symlinks=False)

        for name in OVERLAY:
            source = update_server / name
            target = destination / "opt/atokx3/lib/server" / name
            if target.is_symlink() or not target.is_file():
                raise ValueError(f"unsafe update destination: {target}")
            shutil.copy2(source, target, follow_symlinks=False)
        fcitx_lib = destination / args.fcitx_addon_dir.lstrip("/")
        fcitx_lib.mkdir(parents=True)
        shutil.copy2(addon, fcitx_lib / "atokx3.so", follow_symlinks=False)
        for relative in ("data/atokx3-addon.conf", "data/atokx3-inputmethod.conf"):
            source = ROOT / relative
            if source.is_symlink() or not source.is_file():
                raise ValueError(f"Fcitx metadata missing or unsafe: {source}")
            name = "addon" if "-addon." in source.name else "inputmethod"
            target = destination / args.fcitx_data_dir.lstrip("/") / name / "atokx3.conf"
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target, follow_symlinks=False)
        kana_target = destination / args.data_dir.lstrip("/") / "atokx3/kana-us-mac.xkb"
        kana_target.parent.mkdir(parents=True, exist_ok=True)
        kana_source = ROOT / "data/kana-us-mac.xkb"
        if kana_source.is_symlink() or not kana_source.is_file():
            raise ValueError(f"kana XKB sample missing or unsafe: {kana_source}")
        shutil.copy2(kana_source, kana_target, follow_symlinks=False)

        worker_target = destination / args.lib_dir.lstrip("/") / "atokx3/atok-worker"
        worker_target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(worker, worker_target, follow_symlinks=False)

        if detail_viewer is not None:
            detail_target = destination / args.lib_dir.lstrip("/") / "atokx3/atok-detail-viewer"
            detail_target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(detail_viewer, detail_target, follow_symlinks=False)
            detail_target.chmod(0o755)

        if args.with_gtk2:
            shutil.copytree(client_tree, staged_opt / "lib/client", symlinks=False)
            installed_lib = destination / args.lib_dir.lstrip("/") / "atokx3"
            gtk2_target = installed_lib / "gtk2"
            gtk2_target.mkdir(parents=True)
            for name in bridge_names:
                shutil.copy2(bridge / name, gtk2_target / name, follow_symlinks=False)
            launcher_source = ROOT / "tools/package/installed_gui.py"
            if launcher_source.is_symlink() or not launcher_source.is_file():
                raise ValueError(f"standalone installed GUI launcher is missing or unsafe: {launcher_source}")
            shutil.copy2(launcher_source, installed_lib / "atokx3-tool.py", follow_symlinks=False)
            installed_bridge = "/" + str(pathlib.PurePosixPath(args.lib_dir) / "atokx3/gtk2").lstrip("/")
            layout = {"version": 1, "bridge_dir": installed_bridge, "product_root": "/opt/atokx3"}
            (installed_lib / "installed-gui.json").write_text(json.dumps(layout, sort_keys=True) + "\n", encoding="utf-8")

        if help_tree is not None:
            # Product documentation is published only at the public system doc
            # path. Never create or modify the legacy /opt documentation tree.
            public_doc = destination / "usr/share/doc/atokx3"
            public_doc.parent.mkdir(parents=True, exist_ok=True)
            shutil.copytree(help_tree, public_doc, symlinks=False)
            for item in (public_doc, *public_doc.rglob("*")):
                item.chmod(0o755 if item.is_dir() else 0o644)
            help_lib = destination / args.lib_dir.lstrip("/") / "atokx3"
            help_lib.mkdir(parents=True, exist_ok=True)
            help_opener = help_lib / "atokx3-help-opener"
            shutil.copy2(HELP_OPENER_SOURCE, help_opener, follow_symlinks=False)
            help_opener.chmod(0o755)

        manifest = []
        for path in sorted(p for p in destination.rglob("*") if p.is_file()):
            relative = path.relative_to(destination)
            origin = "update-overlay" if relative.parts[-1] in OVERLAY and relative.parts[:3] == ("opt", "atokx3", "lib") else "base"
            manifest.append(f"{digest(path)}  {relative}  {origin}")
        (destination / "STAGING-MANIFEST.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")
    except Exception:
        # Destination is a new caller-selected scratch path, but leave it intact
        # on failure so evidence can be inspected instead of silently deleting.
        raise
    print(f"PASS staged isolated runtime: {destination}")
    print("Included: ATOK runtime, Fcitx addon and metadata, worker artifact, kana XKB sample")
    if detail_viewer is not None:
        print("Included: optional Qt detail viewer helper")
    if help_tree is not None:
        print("Included: external product help pages and the installed help opener")
    print("Qt settings broker/client are not part of this package")
    print("Excluded: IIIMF packages, host package database, /opt/run, system daemon/config registration, PyQt6 dependency installation")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise SystemExit(2)
