#!/usr/bin/env python3
"""Updated installed dictionaries may be uninstalled without trusting links."""
import pathlib
import tempfile

from check_install import run


def main():
    with tempfile.TemporaryDirectory(prefix="atok-updated-dic-", dir="/tmp/opencode") as tmp:
        parent = pathlib.Path(tmp)
        root, stage = parent / "root", parent / "stage"
        root.mkdir()
        names = ("a.dic", "b.DRT", "c.dar", "d.DXP")
        for name in (*names, "keep.txt"):
            path = stage / "opt/atokx3/share/systemdic" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("original")
        result = run("--root", root, "--stage", stage, "--apply")
        assert result.returncode == 0, result.stderr
        directory = root / "opt/atokx3/share/systemdic"
        for name in names:
            path = directory / name
            path.unlink()
            path.write_text("updated")
        extra = directory / "user-added.dic"
        extra.write_text("preserve")
        dry = run("--root", root, "--uninstall")
        assert dry.returncode == 0, dry.stderr
        assert all((directory / name).read_text() == "updated" for name in names)
        sentinel = parent / "sentinel"
        sentinel.write_text("safe")
        target = directory / names[0]
        target.unlink()
        target.symlink_to(sentinel)
        rejected = run("--root", root, "--uninstall", "--apply")
        assert rejected.returncode != 0 and sentinel.read_text() == "safe"
        assert (directory / names[1]).exists()
        target.unlink()
        target.write_text("updated")
        (directory / "keep.txt").write_text("changed")
        rejected = run("--root", root, "--uninstall", "--apply")
        assert rejected.returncode != 0 and (directory / names[1]).exists()
        (directory / "keep.txt").write_text("original")
        result = run("--root", root, "--uninstall", "--apply")
        assert result.returncode == 0, result.stderr
        assert all(not (directory / name).exists() for name in names)
        assert extra.read_text() == "preserve" and sentinel.read_text() == "safe"
    print("PASS updated system dictionaries and uninstall safety")


if __name__ == "__main__":
    main()
