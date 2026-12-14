#!/usr/bin/env python3
"""Audit Git's index, not .gitignore assumptions, before committing/publishing."""
import pathlib
import subprocess
import argparse

root = pathlib.Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument("--working-tree", action="store_true", help="Also check unstaged/new non-ignored source files")
options = parser.parse_args()
command = ["git", "ls-files", "--cached", "-z"]
if options.working_tree:
    command += ["--others", "--exclude-standard"]
names = subprocess.check_output(command, cwd=root).split(b"\0")
allowed = {".c", ".cpp", ".h", ".py", ".sh", ".md", ".log", ".json", ".sha256"}
special = {"LICENSE", ".gitignore", "Makefile", "CMakeLists.txt", "tools/probe/passwd", "tools/docker/Dockerfile",
            "tools/docker/fcitx5/Dockerfile", "tools/docker/Dockerfile.detail",
            "tools/docker/propertyaux/Dockerfile",
            "tools/docker/propertyaux/diagnostic.Dockerfile", "tools/docker/dicut/Dockerfile",
             "tools/docker/dicut-ui/Dockerfile", "tools/docker/dicut/diagnostic.Dockerfile",
             "tools/docker/installed-gtk2/Dockerfile", "tools/docker/Dockerfile.kwin-probe",
             "tools/probe/kwin_candidate_geometry.js",
             "tests/probe/test_kwin_candidate_geometry.js",
             "tools/probe/kwin_detail_placement.js",
             "src/detail/placement_script.qrc",
             "tests/probe/test_kwin_detail_placement.js",
            "tools/probe/CMakeLists.txt", "tools/probe/kwin_panel_observer.js",
            "tools/probe/kwin_panel_move_once.js", "tests/probe/test_kwin_panel_observer.js",
            "tools/docker/Dockerfile.kwin-isolated",
            "data/atokx3-addon.conf", "data/atokx3-inputmethod.conf", "data/kana-custom.xkb",
            "data/kana-us-mac.xkb"}
errors = []
count = 0
for raw in names:
    if not raw:
        continue
    name = raw.decode("utf-8")
    count += 1
    path = pathlib.PurePosixPath(name)
    file = root / name
    if options.working_tree and not file.exists() and not file.is_symlink():
        continue  # Intentionally removed tracked files are absent from the worktree.
    if name not in special and path.suffix not in allowed:
        errors.append(f"Unapproved file type: {name}")
    if any(part in {"build", "runtime", "stores", "external", "media", "root", "update", "source"} for part in path.parts):
        errors.append(f"Excluded asset/output directory: {name}")
    if options.working_tree:
        if file.is_symlink() or not file.is_file():
            errors.append(f"Non-regular working file: {name}")
            continue
        data = file.read_bytes()
    else:
        mode = subprocess.check_output(["git", "ls-files", "--stage", "--", name], cwd=root).decode().split()[0]
        if mode not in {"100644", "100755"}:
            errors.append(f"Non-regular Git entry: {name}")
        data = subprocess.check_output(["git", "show", ":" + name], cwd=root)
    if b"\0" in data or data.startswith((b"\x7fELF", b"PK\x03\x04", b"!<arch>\n", b"\x1f\x8b")):
        errors.append(f"Binary/archive data: {name}")
    try:
        data.decode("utf-8")
    except UnicodeDecodeError:
        errors.append(f"Not UTF8 text: {name}")
    if any(line.startswith(b"-----BEGIN ") and line.endswith(b"PRIVATE KEY-----") for line in data.splitlines()):
        errors.append(f"Private key: {name}")
if not count:
    errors.append("Empty index; stage the explicit source/document paths first")
if errors:
    raise SystemExit("\n".join(errors))
scope = "working-tree" if options.working_tree else "indexed"
print(f"PASS: {count} {scope} files are approved regular UTF8 text; no binaries, archives or asset trees")
