#!/usr/bin/env python3
"""Install ATOK X3 + Fcitx bundle without running vendor setup/package scripts.

Default mode is a read-only dry run. Applying to the host requires --apply and
root. Tests may use --root below /tmp/opencode; that never targets the host.
"""
import argparse
import hashlib
import json
import os
import pathlib
import shutil
import stat
import struct
import subprocess
import sys
import tarfile
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
BASE_DEB = pathlib.Path("bin/deb/ATOK/atokx_20.0-3.0.0_i386.deb")
UPDATE_TAR = pathlib.Path("bin/ATOK/atokxup-20.0-3.0.0.i386.tar.gz")
UPDATE_NAMES = ("atokx3core.so", "atokx3de.so")
MANIFEST = pathlib.Path("var/lib/atokx3-fcitx/manifest.json")
# ATOK updates these dictionaries in place after installation.  They stay
# manifest-owned payload, but their bytes/mode/inode may legitimately differ
# at uninstall time.  Only direct regular-file children of this fixed
# directory with these suffixes (case-insensitive) get that allowance.
SYSTEMDIC_DIRECTORY = ("opt", "atokx3", "share", "systemdic")
UPDATABLE_SYSTEMDIC_SUFFIXES = frozenset({".dic", ".drt", ".dar", ".dxp"})
DETAIL_VIEWER_NAME = "atok-detail-viewer"
DETAIL_RUNTIME = ("libQt6Widgets.so.6", "libQt6Gui.so.6", "libQt6Core.so.6")
HELP_OPENER_NAME = "atokx3-help-opener"
HELP_ENTRY = pathlib.Path("usr/share/doc/atokx3/help/main.html")


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


def run(argv):
    result = subprocess.run(argv, text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError(f"command failed ({result.returncode}): {' '.join(map(str, argv))}\n{result.stderr.strip()}")
    return result.stdout


def normalized_member(name):
    path = pathlib.PurePosixPath(name)
    parts = tuple(part for part in path.parts if part not in ("", "."))
    if path.is_absolute() or any(part == ".." for part in path.parts):
        raise ValueError(f"unsafe archive path: {name}")
    return parts


def extract_update(archive_path, output):
    output.mkdir(parents=True)
    with tarfile.open(archive_path, "r:gz") as archive:
        members = archive.getmembers()
        wanted = {}
        for member in members:
            parts = normalized_member(member.name)
            if member.issym() or member.islnk() or not (member.isdir() or member.isfile()):
                raise ValueError(f"update archive link/special member rejected: {member.name}")
            if parts[:2] == ("opt", "run"):
                raise ValueError("update archive contains forbidden /opt/run payload")
            if parts and parts[0] != "opt":
                raise ValueError(f"unexpected update archive root: {member.name}")
            if len(parts) > 1 and parts[1] != "atokx3":
                raise ValueError(f"unexpected update payload prefix: {member.name}")
            if len(parts) == 5 and parts[:4] == ("opt", "atokx3", "lib", "server") and parts[4] in UPDATE_NAMES:
                if not member.isfile() or parts[4] in wanted:
                    raise ValueError(f"duplicate or non-regular update library: {member.name}")
                wanted[parts[4]] = member
        if set(wanted) != set(UPDATE_NAMES):
            raise ValueError("updater archive is missing allowlisted core/de libraries")
        target_dir = output / "opt/atokx3/lib/server"
        target_dir.mkdir(parents=True)
        for name, member in wanted.items():
            stream = archive.extractfile(member)
            if stream is None:
                raise ValueError(f"cannot read update member {member.name}")
            with stream, (target_dir / name).open("xb") as destination:
                shutil.copyfileobj(stream, destination)


def cmake_paths(build_dir=None):
    """Read the install directories emitted by the current CMake configure."""
    build = ROOT / "build" if build_dir is None else pathlib.Path(build_dir)
    path_file = build / "fcitx5/atokx3-install-paths.txt"
    if path_file.is_symlink() or not path_file.is_file():
        raise ValueError(f"CMake install-path metadata is missing or unsafe ({path_file}); configure the current Fcitx build first")
    result = {}
    for line in path_file.read_text(encoding="utf-8").splitlines():
        key, separator, value = line.partition("=")
        if not separator or key not in {"FCITX_ADDON_DIR", "FCITX_DATA_DIR", "LIBDIR", "DATADIR"}:
            raise ValueError(f"invalid CMake install-path metadata line: {line!r}")
        if key in result:
            raise ValueError(f"duplicate CMake install-path metadata key: {key}")
        directory = pathlib.PurePosixPath(value)
        if (not directory.is_absolute() or directory == pathlib.PurePosixPath("/") or ".." in directory.parts or
                str(directory) != value or "\x00" in value):
            raise ValueError(f"invalid CMake install directory for {key}: {value!r}")
        result[key] = value
    required = {"FCITX_ADDON_DIR", "FCITX_DATA_DIR", "LIBDIR", "DATADIR"}
    if result.keys() != required:
        raise ValueError("CMake install-path metadata must define each of the four required keys exactly once")
    return result


def checked_build_dir(value):
    """Resolve the build tree that contains fcitx5/ and worker/ outputs."""
    if value is None:
        return ROOT / "build"
    requested = pathlib.Path(value).expanduser()
    if requested.is_symlink():
        raise ValueError(f"build directory must not be a symlink: {requested}")
    build = requested.resolve(strict=True)
    if not build.is_dir():
        raise ValueError(f"build directory must be an existing directory: {build}")
    return build


def detail_viewer_from_build(build):
    """Return the opt-in viewer artifact when the build tree contains one."""
    candidate = build / "fcitx5" / DETAIL_VIEWER_NAME
    if candidate.exists() or candidate.is_symlink():
        return candidate
    return None


def stage_detail_viewers(stage):
    return [path for path in stage.glob(f"usr/lib/**/atokx3/{DETAIL_VIEWER_NAME}") if path.exists() or path.is_symlink()]


def validate_detail_stage(stage):
    """Require a non-symlink executable helper whenever a stage carries one."""
    helpers = stage_detail_viewers(stage)
    if len(helpers) > 1:
        raise ValueError("stage contains more than one atok-detail-viewer helper")
    for path in helpers:
        info = path.lstat()
        if not stat.S_ISREG(info.st_mode) or not info.st_mode & 0o111:
            raise ValueError(f"staged detail viewer must be a regular executable file: {path}")


def stage_help_openers(stage):
    # LIBDIR is configurable (including /usr/local/lib and /usr/lib64), so
    # validate every staged opener rather than assuming Debian's /usr/lib.
    return [path for path in stage.rglob(HELP_OPENER_NAME)
            if path.exists() or path.is_symlink()]


def validate_help_stage(stage):
    """Require a complete, non-symlink help payload whenever the opener is staged.

    Older synthetic stages and the fresh-trial path do not carry Help at all;
    they remain valid.  An installed bundle that includes the opener, however,
    must also include the fixed product entry page and an executable opener.
    """
    openers = stage_help_openers(stage)
    if len(openers) > 1:
        raise ValueError("stage contains more than one help opener")
    if not openers:
        return
    # The LE is also named atokx3.so, at usr/lib/iiim/le/atokx3/. Identify
    # only the Fcitx module by its exact terminal path components; never treat
    # every same-basename product module as an addon candidate.
    addon_candidates = [path for path in stage.rglob("atokx3.so")
                        if path.parts[-2:] == ("fcitx5", "atokx3.so") and
                        (path.exists() or path.is_symlink())]
    # Legacy hand-built/synthetic stages without an addon remain useful for
    # install ownership tests. Production stages always include exactly one.
    if addon_candidates:
        if len(addon_candidates) != 1:
            raise ValueError("system install stage must contain exactly one Fcitx addon with Help")
        addon = addon_candidates[0]
        addon_info = addon.lstat()
        if not stat.S_ISREG(addon_info.st_mode):
            raise ValueError("staged Fcitx addon must be a regular non-symlink file")
        expected = "/" + str(openers[0].relative_to(stage))
        try:
            embedded = expected.encode("ascii") in addon.read_bytes()
        except (OSError, UnicodeEncodeError) as error:
            raise ValueError("cannot verify staged Fcitx addon Help path") from error
        if not embedded:
            raise ValueError("staged Fcitx addon Help path does not match staged opener; "
                             "rebuild addon and stage with the same LIBDIR")
    opener_info = openers[0].lstat()
    if not stat.S_ISREG(opener_info.st_mode) or not opener_info.st_mode & 0o111:
        raise ValueError(f"staged help opener must be a regular executable file: {openers[0]}")
    entry = stage / HELP_ENTRY
    if entry.is_symlink() or not entry.is_file() or not stat.S_ISREG(entry.lstat().st_mode):
        raise ValueError("system install stage with a help opener must contain the product help entry page")
    help_root = entry.parent
    for path in (help_root, *help_root.rglob("*")):
        info = path.lstat()
        if stat.S_ISLNK(info.st_mode):
            raise ValueError(f"system install help tree must not contain symlinks: {path}")
        if path.is_dir():
            if not stat.S_ISDIR(info.st_mode):
                raise ValueError(f"system install help tree contains an unsafe directory: {path}")
        elif not stat.S_ISREG(info.st_mode):
            raise ValueError(f"system install help tree contains a non-regular file: {path}")
    public_root = stage / "usr/share/doc/atokx3"
    if public_root.exists() or public_root.is_symlink():
        if not public_root.is_dir() or public_root.is_symlink():
            raise ValueError("published Help documentation root must be a real directory")
        for path in (public_root, *public_root.rglob("*")):
            info = path.lstat()
            if (info.st_uid not in (0, os.getuid()) or info.st_mode & 0o022 or
                    stat.S_ISLNK(info.st_mode)):
                raise ValueError(f"published Help tree ownership or permissions are unsafe: {path}")
            if stat.S_ISDIR(info.st_mode):
                continue
            if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or not info.st_mode & 0o444:
                raise ValueError(f"published Help tree contains an unsafe file: {path}")
        for required in (public_root / "help/main.html", public_root / "information/license.html"):
            if not required.is_file() or required.is_symlink():
                raise ValueError(f"published Help tree is incomplete: {required}")


def _is_x86_64_soname(line, library):
    """Match exactly one ldconfig SONAME entry for the x86-64 ABI."""
    tokens = line.split()
    if len(tokens) < 4 or tokens[0] != library or tokens[2] != "=>":
        return False
    architecture = tokens[1]
    if not (architecture.startswith("(") and architecture.endswith(")")):
        return False
    tags = {tag.strip().lower() for tag in architecture[1:-1].split(",")}
    if "x86-64" not in tags:
        return False
    # ldconfig's ABI tag is authoritative, but never accept a path that
    # unambiguously names the i386/32-bit library tree.
    path = tokens[3].lower()
    return not ("i386-linux-gnu" in path or "/lib32/" in path or "/usr/lib32/" in path)


def require_detail_runtime(root=pathlib.Path("/")):
    """Check the 64-bit x86-64 Qt6 runtime without ldd, package installs or code execution."""
    root = pathlib.Path(root)
    if root != pathlib.Path("/"):
        return
    try:
        result = subprocess.run(["ldconfig", "-p"], check=False, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    except OSError as error:
        raise ValueError("Qt6 runtime preflight failed: ldconfig is unavailable; no files were written") from error
    if result.returncode:
        raise ValueError("Qt6 runtime preflight failed: ldconfig cache is unavailable; no files were written")
    lines = result.stdout.splitlines()
    missing = [library for library in DETAIL_RUNTIME
               if not any(_is_x86_64_soname(line, library) for line in lines)]
    if missing:
        raise ValueError("64-bit x86-64 Qt6 runtime preflight for atok-detail-viewer failed; no files were written:\n  - " +
                         "\n  - ".join(f"{library} (install the distro's x86-64 Qt6 Widgets runtime; "
                                      "a 32-bit GTK2/iiim runtime is not sufficient; "
                                       "this installer never installs packages)" for library in missing))


def require_audio_runtime(root=pathlib.Path("/"), player=pathlib.Path("/usr/bin/ffplay")):
    """Check the fixed ffplay executable without running it or probing staging roots."""
    root = pathlib.Path(root)
    if root != pathlib.Path("/"):
        return
    player = pathlib.Path(player)
    try:
        info = player.lstat()
        if not stat.S_ISREG(info.st_mode) or not info.st_mode & 0o111 or info.st_mode & 0o022:
            raise ValueError("unsafe file type, permissions, or missing execute bit")
        with player.open("rb") as stream:
            header = stream.read(64)
    except (OSError, ValueError) as error:
        raise ValueError("Audio playback requires a safe 64-bit x86-64 ffplay executable "
                         "(provided by the ffmpeg package); no files were written and "
                         "this installer never installs packages") from error
    valid = (len(header) >= 20 and header[:7] == b"\x7fELF\x02\x01\x01" and
             struct.unpack_from("<H", header, 18)[0] == 62)
    if not valid:
        raise ValueError("Audio playback requires a safe 64-bit x86-64 /usr/bin/ffplay "
                         "from the ffmpeg package; no files were written and "
                         "this installer never installs packages")


def assemble(assets_root, destination, propertyaux_bridge=None, with_gtk2=False,
             detail_viewer=None, build_dir=None):
    if not with_gtk2:
        raise ValueError("system assembly requires --with-gtk2")
    if propertyaux_bridge is None:
        raise ValueError("system assembly requires --propertyaux-bridge DIR")
    build = checked_build_dir(build_dir)
    addon = build / "fcitx5/atokx3.so"
    worker = build / "worker/atok-worker"
    paths = cmake_paths(build)
    for path in (addon, worker):
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"required built executable/module missing: {path}")
    if detail_viewer is None:
        detail_viewer = detail_viewer_from_build(build)
    atok = assets_root / "ATOKX3"
    up2 = assets_root / "atokx3up2"
    for item in (atok, up2):
        if item.is_symlink() or not item.is_dir() or ROOT == item.resolve() or ROOT in item.resolve().parents:
            raise ValueError(f"expected external, non-symlink product directory: {item}")
    deb = atok / BASE_DEB
    updater = up2 / UPDATE_TAR
    if not deb.is_file() or deb.is_symlink() or not updater.is_file() or updater.is_symlink():
        raise ValueError("required ATOK base Debian data package or up2 tar is missing")
    if shutil.which("dpkg-deb") is None:
        raise ValueError("dpkg-deb is required for data-only extraction; no packages will be installed")
    scratch = destination / "extracted"
    product = scratch / "product"
    base = product / "root"
    update = product / "update"
    base.mkdir(parents=True)
    run(["dpkg-deb", "-x", str(deb), str(base)])
    extract_update(updater, update)
    stage = destination / "stage"
    command = [sys.executable, str(ROOT / "tools/package/stage_runtime.py"), str(product), str(stage),
         "--addon", str(addon), "--worker", str(worker),
         "--fcitx-addon-dir", paths["FCITX_ADDON_DIR"],
         "--fcitx-data-dir", paths["FCITX_DATA_DIR"],
         "--lib-dir", paths["LIBDIR"], "--data-dir", paths["DATADIR"], "--with-gtk2",
         # Installed bundles always include the product help tree and opener;
         # the fresh-trial and older synthetic stages remain unchanged.
         "--with-help"]
    command += ["--propertyaux-bridge", str(propertyaux_bridge)]
    if detail_viewer is not None:
        command += ["--detail-viewer", str(detail_viewer)]
    run(command)
    return stage, paths


def safe_relative(path):
    relative = pathlib.PurePosixPath(path)
    if relative.is_absolute() or not relative.parts or any(part in ("", ".", "..") for part in relative.parts):
        raise ValueError(f"unsafe install-relative path: {path}")
    return pathlib.Path(*relative.parts)


def validate_gtk2_stage(stage):
    """Require a complete GTK2 payload before any system-root write."""
    metadata_files = list(stage.glob("usr/lib/**/atokx3/installed-gui.json"))
    if len(metadata_files) != 1:
        raise ValueError("system install stage must contain exactly one installed-gui.json under usr/lib")
    if not stat.S_ISREG(metadata_files[0].lstat().st_mode):
        raise ValueError("installed-gui.json must be a regular non-symlink file")
    installed_lib = metadata_files[0].parent
    required = [stage / "opt/atokx3/lib/client/xaux/PropertyAux",
                stage / "opt/atokx3/lib/client/xaux/DicUTAux"] + [
        installed_lib / relative for relative in (
            "atokx3-tool.py", "gtk2/propertyaux-launcher",
            "gtk2/libiiimcf.so.3", "gtk2/libiiimp.so.1")]
    missing = [str(path.relative_to(stage)) for path in required
               if not path.exists() or not stat.S_ISREG(path.lstat().st_mode)]
    if missing:
        raise ValueError("system install stage lacks required GTK2 PropertyAux/DicUT files: " + ", ".join(missing))
    layout = json.loads(metadata_files[0].read_text(encoding="utf-8"))
    bridge_dir = layout.get("bridge_dir")
    expected_bridge = "/" + str(installed_lib.relative_to(stage) / "gtk2")
    if layout.get("version") != 1 or layout.get("product_root") != "/opt/atokx3" or bridge_dir != expected_bridge:
        raise ValueError("system install stage has invalid installed-gui.json metadata")


def preflight(root, files):
    if root.is_symlink() or not root.is_dir():
        raise ValueError(f"installation root must be an existing real directory: {root}")
    if (root / MANIFEST).exists() or (root / MANIFEST).is_symlink():
        raise ValueError("an ATOK Fcitx installer manifest already exists; upgrades are not implemented")
    missing_dirs = set()
    install_paths = [safe_relative(relative) for relative, _source in files]
    install_paths.append(safe_relative(MANIFEST))
    for rel in install_paths:
        current = root
        for part in rel.parts[:-1]:
            current = current / part
            try:
                info = current.lstat()
            except FileNotFoundError:
                missing_dirs.add(current)
                continue
            if not stat.S_ISDIR(info.st_mode):
                raise ValueError(f"install path component is not a real directory (symlink rejected): {current}")
            if root == pathlib.Path("/") and (info.st_uid != 0 or info.st_mode & 0o022):
                raise ValueError(f"system install parent must be root-owned and not group/world writable: {current}")
        target = root / rel
        if target.exists() or target.is_symlink():
            raise ValueError(f"refusing to overwrite existing path: {target}")
    return sorted(missing_dirs, key=lambda item: (len(item.parts), str(item)))


def install(root, stage):
    validate_detail_stage(stage)
    validate_help_stage(stage)
    files = [(path.relative_to(stage), path) for path in stage.rglob("*")
             if path.is_file() and path.name != "STAGING-MANIFEST.txt"]
    files.sort(key=lambda item: str(item[0]))
    dirs = preflight(root, files)
    manifest_path = root / MANIFEST
    manifest_dirs = []
    created_files = []
    created_dirs = []
    records = []
    try:
        for directory in dirs:
            try:
                directory.mkdir(mode=0o755)
                created_dirs.append((directory, directory.lstat().st_dev, directory.lstat().st_ino))
                directory.chmod(0o755)
                manifest_dirs.append({"path": str(directory.relative_to(root)),
                                      "device": directory.lstat().st_dev,
                                      "inode": directory.lstat().st_ino})
            except FileExistsError:
                if not stat.S_ISDIR(directory.lstat().st_mode):
                    raise ValueError(f"directory appeared during install and is not safe: {directory}")
        for relative, source in files:
            rel = safe_relative(relative)
            target = root / rel
            src_info = source.lstat()
            if not stat.S_ISREG(src_info.st_mode):
                raise ValueError(f"staged payload is not a regular file: {source}")
            mode = 0o755 if src_info.st_mode & 0o111 else 0o644
            source_fd = os.open(source, os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0))
            try:
                target_fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL |
                                    getattr(os, "O_NOFOLLOW", 0), mode)
            except Exception:
                os.close(source_fd)
                raise
            info = os.fstat(target_fd)
            created_files.append((target, info.st_dev, info.st_ino))
            os.fchmod(target_fd, mode)
            try:
                with os.fdopen(source_fd, "rb", closefd=True) as src, os.fdopen(target_fd, "wb", closefd=True) as dst:
                    shutil.copyfileobj(src, dst, 1024 * 1024)
                    dst.flush()
                    os.fsync(dst.fileno())
            except Exception:
                raise
            records.append({"path": str(rel), "sha256": digest(target), "mode": oct(mode),
                            "device": info.st_dev, "inode": info.st_ino})
        manifest = {"format": 2, "files": records, "created_directories": manifest_dirs}
        if not manifest_path.parent.is_dir():
            raise ValueError("installer manifest parent directory was not safely prepared")
        manifest_fd = os.open(manifest_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL |
                              getattr(os, "O_NOFOLLOW", 0), 0o644)
        manifest_info = os.fstat(manifest_fd)
        created_files.append((manifest_path, manifest_info.st_dev, manifest_info.st_ino))
        os.fchmod(manifest_fd, 0o644)
        with os.fdopen(manifest_fd, "w", encoding="utf-8") as stream:
            json.dump(manifest, stream, indent=2)
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        print(f"PASS installed {len(records)} files under {root}")
    except BaseException:
        for path, device, inode in reversed(created_files):
            try:
                info = path.lstat()
                if stat.S_ISREG(info.st_mode) and (info.st_dev, info.st_ino) == (device, inode):
                    path.unlink()
            except FileNotFoundError:
                pass
        for path, device, inode in reversed(created_dirs):
            try:
                info = path.lstat()
                if stat.S_ISDIR(info.st_mode) and (info.st_dev, info.st_ino) == (device, inode):
                    path.rmdir()
            except (FileNotFoundError, OSError):
                pass
        raise


def checked_path(root, relative):
    rel = safe_relative(relative)
    current = root
    for part in rel.parts[:-1]:
        current /= part
        info = current.lstat()
        if not stat.S_ISDIR(info.st_mode):
            raise ValueError(f"uninstall path component is not a real directory: {current}")
        if root == pathlib.Path("/") and (info.st_uid != 0 or info.st_mode & 0o022):
            raise ValueError(f"unsafe system uninstall parent: {current}")
    return root / rel


def unchanged(path, record):
    info = path.lstat()
    if (not stat.S_ISREG(info.st_mode) or (info.st_dev, info.st_ino) !=
            (record["device"], record["inode"]) or stat.S_IMODE(info.st_mode) != int(record["mode"], 8)
            or info.st_nlink != 1 or digest(path) != record["sha256"]):
        raise ValueError(f"installed file was changed/replaced; refusing to remove anything: {path}")
    return info


def is_updatable_systemdic(relative):
    """True only for direct .dic/.drt/.dar/.dxp children of the fixed system dictionary directory."""
    rel = safe_relative(relative)
    return (len(rel.parts) == len(SYSTEMDIC_DIRECTORY) + 1 and
            rel.parts[:-1] == SYSTEMDIC_DIRECTORY and
            rel.suffix.lower() in UPDATABLE_SYSTEMDIC_SUFFIXES)


def replaceable_systemdic(path):
    """Validate a manifest-owned dictionary that the product may have updated in place.

    The manifest proves the path is ours, so content/mode/inode differences are
    accepted here.  Links and non-regular files are never safe to unlink.
    """
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
        raise ValueError(
            "updated system dictionary is not a safe regular file "
            f"(symlink/hardlink/special file rejected); refusing to remove anything: {path}")
    return info


def uninstall(root, apply):
    manifest_path = checked_path(root, MANIFEST)
    info = manifest_path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_nlink != 1:
        raise ValueError("installer manifest must be a regular, non-hardlinked file")
    if root == pathlib.Path("/") and (info.st_uid != 0 or info.st_mode & 0o022):
        raise ValueError("system manifest must be root-owned and not group/world writable")
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("format") != 2:
        raise ValueError("manifest lacks inode records; automatic removal of old prototype installs is not supported")
    files = manifest["files"]
    if not files or len({item["path"] for item in files}) != len(files):
        raise ValueError("invalid or duplicate manifest file records")
    targets = []
    for record in files:
        if safe_relative(record["path"]) == MANIFEST:
            raise ValueError("manifest must not list itself as a payload")
        path = checked_path(root, record["path"])
        if not path.exists() and not path.is_symlink():
            continue  # Allows retry after an interrupted uninstall.
        updatable = is_updatable_systemdic(record["path"])
        current = replaceable_systemdic(path) if updatable else unchanged(path, record)
        targets.append((path, record, updatable, current))
    directories = []
    for record in manifest["created_directories"]:
        path = checked_path(root, record["path"])
        try:
            current = path.lstat()
        except FileNotFoundError:
            continue
        if not stat.S_ISDIR(current.st_mode) or (current.st_dev, current.st_ino) != (record["device"], record["inode"]):
            raise ValueError(f"installed directory was replaced: {path}")
        directories.append(path)
    if not apply:
        updated = sum(1 for _path, _record, updatable, _info in targets if updatable)
        print(f"DRY-RUN: verified {len(targets)} manifest-owned files "
              f"({updated} updated system dictionaries, {len(targets) - updated} unchanged); "
              "no files removed")
        for path, _record, updatable, _info in targets:
            suffix = " (updated system dictionary)" if updatable else ""
            print(f"  remove {path}{suffix}")
        print("DRY-RUN: per-user dictionaries/settings, profiles, unregistered files and "
              "unrelated files will be retained")
        return
    # Recheck each file immediately before removal. Never recursively remove a directory.
    for path, record, updatable, expected in targets:
        if updatable:
            current = replaceable_systemdic(path)
            if (current.st_dev, current.st_ino) != (expected.st_dev, expected.st_ino):
                raise ValueError(f"updated system dictionary was replaced during uninstall: {path}")
        else:
            unchanged(path, record)
        path.unlink()
    current = manifest_path.lstat()
    if (current.st_dev, current.st_ino) != (info.st_dev, info.st_ino):
        raise ValueError("installer manifest was replaced during uninstall")
    manifest_path.unlink()
    for path in sorted(directories, key=lambda item: len(item.parts), reverse=True):
        try:
            path.rmdir()
        except OSError:
            pass  # Keep directories containing files not installed by us.
    updated = sum(1 for item in targets if item[2])
    print(f"PASS uninstalled {len(targets)} files ({updated} updated system dictionaries); "
          "per-user data and Fcitx profiles retained")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--assets-root", type=pathlib.Path, default=ROOT.parent,
                        help="directory containing external ATOKX3/ and atokx3up2/")
    parser.add_argument("--apply", action="store_true", help="write files (otherwise only print dry-run plan)")
    parser.add_argument("--uninstall", action="store_true", help="verify/remove only unchanged manifest-owned files; preserves user data")
    parser.add_argument("--root", type=pathlib.Path, default=pathlib.Path("/"),
                        help="system root; non-/ roots are restricted to /tmp/opencode for tests")
    parser.add_argument("--stage", type=pathlib.Path,
                        help="use an existing staged tree (for isolated install/uninstall tests)")
    parser.add_argument("--with-gtk2", action="store_true", help="required GTK2 PropertyAux integration (mandatory for assembly)")
    parser.add_argument("--propertyaux-bridge", type=pathlib.Path,
                        help="external prepared PropertyAux bridge directory (three runtime artifacts)")
    parser.add_argument("--build-dir", type=pathlib.Path,
                        help="build tree containing fcitx5/ and worker/ outputs (default: repository build/)")
    parser.add_argument("--detail-viewer", type=pathlib.Path,
                        help="optional built Qt detail viewer helper; auto-detected in the build tree when present")
    args = parser.parse_args()
    root_arg = args.root.expanduser()
    if root_arg.is_symlink():
        raise ValueError("installation root must not be a symlink")
    install_root = root_arg.resolve(strict=True)
    if install_root != pathlib.Path("/"):
        approved_test_root = pathlib.Path("/tmp/opencode").resolve()
        if install_root == approved_test_root or approved_test_root not in install_root.parents:
            raise ValueError("alternate installation roots are only allowed below /tmp/opencode")
        if install_root == ROOT or ROOT in install_root.parents:
            raise ValueError("test install root overlaps repository")
    if args.apply and install_root == pathlib.Path("/") and os.geteuid() != 0:
        raise ValueError("applying to the system root requires root; rerun with sudo after dry-run review")
    if args.uninstall:
        uninstall(install_root, args.apply)
        return
    if args.stage:
        stage_arg = args.stage.expanduser()
        if stage_arg.is_symlink():
            raise ValueError("stage must not be a symlink")
        stage = stage_arg.resolve(strict=True)
        overlaps_root = (install_root != pathlib.Path("/") and
                         (stage == install_root or install_root in stage.parents or stage in install_root.parents))
        if stage == ROOT or ROOT in stage.parents or overlaps_root:
            raise ValueError("stage must be a separate external tree and must not overlap install root")
        if not stage.is_dir():
            raise ValueError("stage must be a real directory")
        validate_detail_stage(stage)
        validate_help_stage(stage)
        if install_root == pathlib.Path("/"):
            from dependency_preflight import require_runtime
            require_runtime(install_root)
            validate_gtk2_stage(stage)
            if stage_detail_viewers(stage):
                require_detail_runtime(install_root)
                require_audio_runtime(install_root)
        files = sorted(path.relative_to(stage) for path in stage.rglob("*")
                       if path.is_file() and path.name != "STAGING-MANIFEST.txt")
        if not files:
            raise ValueError("stage contains no regular payload files")
        if not args.apply:
            preflight(install_root, [(relative, stage / relative) for relative in files])
            print("DRY-RUN: no system files, package database, Fcitx profile, or session settings changed")
            print(f"DRY-RUN: staged payload={stage}; destination root={install_root}; files={len(files)}")
            return
        install(install_root, stage)
        return
    assets_root = args.assets_root.expanduser().resolve(strict=True)
    if not args.with_gtk2:
        raise ValueError("system bundle installation requires --with-gtk2")
    if args.propertyaux_bridge is None:
        raise ValueError("system bundle installation requires --propertyaux-bridge DIR")
    if install_root == pathlib.Path("/"):
        from dependency_preflight import require_runtime
        require_runtime(install_root)
    if assets_root == ROOT or ROOT in assets_root.parents:
        raise ValueError("product directories must remain outside the repository")
    if install_root != pathlib.Path("/") and (assets_root == install_root or assets_root in install_root.parents or install_root in assets_root.parents):
        raise ValueError("test install root overlaps product assets")
    if args.apply and install_root == pathlib.Path("/"):
        loader = pathlib.Path("/lib/ld-linux.so.2")
        if not loader.exists():
            raise ValueError("32-bit ELF loader /lib/ld-linux.so.2 is missing; no packages were installed")

    with tempfile.TemporaryDirectory(prefix="atokx3-fcitx-install-", dir="/tmp") as temporary:
        workspace = pathlib.Path(temporary)
        stage, paths = assemble(assets_root, workspace, args.propertyaux_bridge, args.with_gtk2,
                                detail_viewer=args.detail_viewer, build_dir=args.build_dir)
        validate_detail_stage(stage)
        validate_help_stage(stage)
        helpers = stage_detail_viewers(stage)
        if install_root == pathlib.Path("/") and helpers:
            require_detail_runtime(install_root)
            require_audio_runtime(install_root)
        files = sorted(path.relative_to(stage) for path in stage.rglob("*")
                       if path.is_file() and path.name != "STAGING-MANIFEST.txt")
        if not args.apply:
            preflight(install_root, [(relative, stage / relative) for relative in files])
            print("DRY-RUN: no system files, package database, Fcitx profile, or session settings changed")
            print(f"DRY-RUN: source ATOKX3={assets_root / 'ATOKX3'}")
            print(f"DRY-RUN: source atokx3up2={assets_root / 'atokx3up2'} (allowlisted core/de only)")
            if helpers:
                print(f"DRY-RUN: Qt detail viewer={helpers[0].relative_to(stage)} "
                      "(requires the 64-bit Qt6 Widgets runtime; no packages are installed)")
            print(f"DRY-RUN: destination root={install_root}; files={len(files)}")
            print("DRY-RUN: Fcitx input method selection remains per-user")
            for relative in files:
                print(f"  {install_root / relative}")
            return
        install(install_root, stage)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, tarfile.TarError, KeyError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        raise SystemExit(2)
