#!/usr/bin/env python3
"""Exercise the system installer only against disposable roots under /tmp."""
import hashlib
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import importlib.util
from unittest.mock import patch

ROOT = pathlib.Path(__file__).resolve().parents[2]


def run(*args):
    return subprocess.run([sys.executable, str(ROOT / "tools/package/install_system.py"),
                           *map(str, args)],
                          text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)


def hashfile(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    with tempfile.TemporaryDirectory(prefix="atok-installer-check-", dir="/tmp/opencode") as temp:
        parent = pathlib.Path(temp)
        root = parent / "root"
        root.mkdir(mode=0o700)
        stage = parent / "stage"
        for relative, content in {
            "opt/atokx3/lib/server/atokx3core.so": b"synthetic core",
            "etc/opt/atokx3/atokx3server.cf": b"synthetic config",
            "usr/lib/iiim/le/atokx3/atokx3.so": b"synthetic LE",
            "usr/lib/x86_64-linux-gnu/fcitx5/atokx3.so": b"synthetic addon",
            "usr/lib/x86_64-linux-gnu/atokx3/atok-worker": b"synthetic worker",
            "usr/share/fcitx5/inputmethod/atokx3.conf": b"synthetic metadata",
        }.items():
            target = stage / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(content)
        outside = parent / "symlink-sentinel"
        outside.write_text("untouched\n", encoding="utf-8")
        (root / "run").mkdir()
        (root / "run/sentinel").write_text("runtime tree untouched\n", encoding="utf-8")
        (root / "var").mkdir()
        (root / "var/run").symlink_to("../run")
        data = root / "usr/share/fcitx5"
        data.mkdir(parents=True)
        (data / "unrelated-addon.conf").write_text("keep\n", encoding="utf-8")

        dry = run("--root", root, "--stage", stage)
        assert dry.returncode == 0, dry.stdout + dry.stderr
        assert "DRY-RUN" in dry.stdout
        assert not (root / "opt/atokx3").exists()
        assert outside.read_text(encoding="utf-8") == "untouched\n"

        applied = run("--root", root, "--stage", stage, "--apply")
        assert applied.returncode == 0, applied.stdout + applied.stderr
        assert "PASS installed" in applied.stdout
        assert (root / "var/run").is_symlink()
        assert (root / "var/run/sentinel").read_text(encoding="utf-8") == "runtime tree untouched\n"
        assert outside.read_text(encoding="utf-8") == "untouched\n"
        assert (data / "unrelated-addon.conf").read_text(encoding="utf-8") == "keep\n"
        expected = (
            "opt/atokx3/lib/server/atokx3core.so",
            "etc/opt/atokx3/atokx3server.cf",
            "usr/lib/x86_64-linux-gnu/fcitx5/atokx3.so",
            "usr/lib/x86_64-linux-gnu/atokx3/atok-worker",
            "usr/share/fcitx5/inputmethod/atokx3.conf",
            "usr/lib/iiim/le/atokx3/atokx3.so",
        )
        for relative in expected:
            assert (root / relative).is_file(), relative
        manifest = json.loads((root / "var/lib/atokx3-fcitx/manifest.json").read_text())
        assert len(manifest["files"]) == len(expected)
        for record in manifest["files"]:
            assert hashfile(root / record["path"]) == record["sha256"]

        before = {path: hashfile(root / path) for path in expected}
        refused = run("--root", root, "--stage", stage, "--apply")
        assert refused.returncode == 2
        assert "manifest already exists" in refused.stderr
        assert before == {path: hashfile(root / path) for path in expected}
        repeat_dry = run("--root", root, "--stage", stage)
        assert repeat_dry.returncode == 2 and "manifest already exists" in repeat_dry.stderr

        # Refuse the whole uninstall before removing any payload if one file changed.
        changed = root / expected[4]
        original = changed.read_bytes()
        changed.write_bytes(original + b"\n# user change\n")
        refused_remove = run("--root", root, "--uninstall", "--apply")
        assert refused_remove.returncode == 2 and "changed/replaced" in refused_remove.stderr
        assert all((root / path).exists() for path in expected)
        changed.write_bytes(original)
        backup = changed.with_name(changed.name + ".backup")
        changed.rename(backup)
        changed.write_bytes(original)
        changed.chmod(backup.stat().st_mode)
        replaced_remove = run("--root", root, "--uninstall", "--apply")
        assert replaced_remove.returncode == 2 and "changed/replaced" in replaced_remove.stderr
        changed.unlink()
        backup.rename(changed)
        unrelated = root / "opt/atokx3/keep-user-file"
        unrelated.write_text("keep\n")
        user_data = root / "home/native/.local/share/atokx3/le-store/sentinel"
        user_data.parent.mkdir(parents=True)
        user_data.write_text("keep user data\n")
        dry_remove = run("--root", root, "--uninstall")
        assert dry_remove.returncode == 0, dry_remove.stderr
        assert before == {path: hashfile(root / path) for path in expected}
        removed = run("--root", root, "--uninstall", "--apply")
        assert removed.returncode == 0, removed.stderr
        assert all(not (root / path).exists() for path in expected)
        assert not (root / "var/lib/atokx3-fcitx/manifest.json").exists()
        assert unrelated.read_text() == "keep\n" and user_data.read_text() == "keep user data\n"
        assert (root / "var/run").is_symlink()
        again = run("--root", root, "--stage", stage, "--apply")
        assert again.returncode == 0, again.stderr

        # Full asset assembly is deliberately fail-closed when the required
        # GTK2 bridge was not explicitly supplied.
        missing_bridge = run("--root", root, "--with-gtk2")
        assert missing_bridge.returncode != 0 and "--propertyaux-bridge" in missing_bridge.stderr

        symlink_root = parent / "symlink-root"
        symlink_root.mkdir(mode=0o700)
        target = parent / "target-dir"
        target.mkdir()
        (symlink_root / "opt").symlink_to(target)
        symlink_result = run("--root", symlink_root, "--stage", stage, "--apply")
        assert symlink_result.returncode == 2
        assert "symlink rejected" in symlink_result.stderr
        assert list(target.iterdir()) == []
        symlink_dry = run("--root", symlink_root, "--stage", stage)
        assert symlink_dry.returncode == 2 and "symlink rejected" in symlink_dry.stderr
        # Inject a write failure after copying one file: rollback must remove only our files.
        spec = importlib.util.spec_from_file_location("installer", ROOT / "tools/package/install_system.py")
        installer = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(installer)
        rollback_root = parent / "rollback-root"
        rollback_root.mkdir()
        (rollback_root / "sentinel").write_text("keep\n")
        small_stage = parent / "small-stage"
        small_stage.mkdir()
        for name in ("a", "b", "c"):
            path = small_stage / "usr/share/atokx3" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
        original_copy = installer.shutil.copyfileobj
        copies = 0
        def failing_copy(*args, **kwargs):
            nonlocal copies
            copies += 1
            if copies == 2:
                raise OSError("injected write failure")
            return original_copy(*args, **kwargs)
        with patch.object(installer.shutil, "copyfileobj", failing_copy):
            try:
                installer.install(rollback_root, small_stage)
            except OSError as error:
                assert "injected" in str(error)
            else:
                raise AssertionError("expected injected installer failure")
        assert sorted(path.name for path in rollback_root.iterdir()) == ["sentinel"]
        old_mask = os.umask(0o077)
        try:
            installer.install(rollback_root, small_stage)
        finally:
            os.umask(old_mask)
        assert (rollback_root / "usr/share/atokx3/a").stat().st_mode & 0o777 == 0o644
        installer.uninstall(rollback_root, True)
        assert sorted(path.name for path in rollback_root.iterdir()) == ["sentinel"]
        print("PASS installer dry-run and apply confined to disposable root")
        print("PASS installs allowlisted payload/manifest; preserves /var/run -> /run and unrelated Fcitx files")
        print("PASS refuses repeat install and symlinked destination without outside writes")
        print("PASS uninstall dry-run, changed/replaced file refusal, unrelated/user data preservation and reinstall")
        print("PASS interrupted-copy rollback and restrictive-umask install/uninstall")


if __name__ == "__main__":
    main()
