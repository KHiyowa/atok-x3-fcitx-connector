#!/usr/bin/env python3
"""Exercise the staging prototype using external product assets only."""
import hashlib
import os
import pathlib
import subprocess
import sys
import tarfile
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/probe"))
from external_paths import assets
sys.path.insert(0, str(ROOT / "tools/package"))
from install_system import cmake_paths


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    external = assets()
    addon = ROOT / "build/fcitx5/atokx3.so"
    worker = ROOT / "build/worker/atok-worker"
    bridge = ROOT / "build/installer-propertyaux"
    assert addon.is_file(), "build the current Fcitx addon before checking the stage bundle"
    assert worker.is_file(), "build the native worker before checking the stage bundle"
    required_bridge = ("propertyaux-launcher", "libiiimcf.so.3", "libiiimp.so.1")
    assert all((bridge / name).is_file() and not (bridge / name).is_symlink() for name in required_bridge), \
        "build the GTK2 PropertyAux bridge with tools/package/build-installer-bundle.sh"
    base = external / "root/opt/atokx3/lib/server"
    update = external / "update/opt/atokx3/lib/server"
    with tempfile.TemporaryDirectory(prefix="atok-stage-check-", dir="/tmp/opencode") as temporary:
        scratch = pathlib.Path(temporary)
        base_deb = external / "media/ATOKX3/bin/deb/ATOK/atokx_20.0-3.0.0_i386.deb"
        update_tar = external / "media/atokx3up2/bin/ATOK/atokxup-20.0-3.0.0.i386.tar.gz"
        package_root = scratch / "base-deb"
        package_root.mkdir()
        unpack = subprocess.run(["dpkg-deb", "-x", str(base_deb), str(package_root)],
                                text=True, capture_output=True)
        assert unpack.returncode == 0, unpack.stdout + unpack.stderr
        assert not (package_root / "var/run").exists(), "base data package unexpectedly contains /var/run"
        for relative in ("usr/lib/iiim/le/atokx3/atokx3.so",
                         "opt/atokx3/lib/server/atokx3core.so",
                         "opt/atokx3/lib/server/atokx3de.so",
                         "etc/opt/atokx3/atokx3server.cf",
                         "opt/atokx3/share/systemdic/atok20.dic"):
            assert sha(package_root / relative) == sha(external / "root" / relative), relative
        with tarfile.open(update_tar, "r:gz") as archive:
            members = archive.getmembers()
            assert not any(member.issym() or member.islnk() for member in members), "update archive links need explicit review"
            unsafe = [member.name for member in members if member.name.lstrip("./").startswith("opt/run/")]
            assert not unsafe, f"unexpected /opt/run payload members: {unsafe}"
            var_run = [member.name for member in members
                       if member.name.lstrip("./").startswith("var/run/")]
            assert not var_run, f"unexpected /var/run payload members: {var_run}"
            for name in ("atokx3core.so", "atokx3de.so"):
                member = archive.getmember("./opt/atokx3/lib/server/" + name)
                stream = archive.extractfile(member)
                assert stream and hashlib.sha256(stream.read()).hexdigest() == sha(update / name), name

        simulated = scratch / "simulated-host"
        simulated.mkdir()
        target = scratch / "stage"
        sentinel = scratch / "outside-symlink-target"
        sentinel.write_text("must remain unchanged\n", encoding="utf-8")
        (simulated / "run").mkdir()
        (simulated / "run/sentinel").write_text("keep runtime tree\n", encoding="utf-8")
        (simulated / "var").mkdir()
        (simulated / "var/run").symlink_to("../run")

        dry = subprocess.run([sys.executable, str(ROOT / "tools/package/stage_runtime.py"),
                              str(external), str(target), "--addon", str(addon),
                              "--worker", str(worker), "--with-gtk2", "--propertyaux-bridge", str(bridge),
                              "--dry-run"], text=True, capture_output=True)
        assert dry.returncode == 0, dry.stdout + dry.stderr
        assert "atokx3core.so" in dry.stdout and "atokx3de.so" in dry.stdout
        assert not target.exists()
        assert (simulated / "var/run").is_symlink()
        assert (simulated / "var/run/sentinel").read_text(encoding="utf-8") == "keep runtime tree\n"
        assert sentinel.read_text(encoding="utf-8") == "must remain unchanged\n"

        result = subprocess.run([sys.executable, str(ROOT / "tools/package/stage_runtime.py"),
                                 str(external), str(target), "--addon", str(addon),
                                 "--worker", str(worker), "--with-gtk2", "--propertyaux-bridge", str(bridge)],
                                text=True, capture_output=True)
        assert result.returncode == 0, result.stdout + result.stderr
        assert (simulated / "var/run").is_symlink()
        assert (simulated / "var/run/sentinel").read_text(encoding="utf-8") == "keep runtime tree\n"
        assert sentinel.read_text(encoding="utf-8") == "must remain unchanged\n"
        assert (target / "usr/lib/iiim/le/atokx3/atokx3.so").is_file()
        assert (target / "etc/opt/atokx3/atokx3server.cf").is_file()
        assert (target / "opt/atokx3/share/systemdic/atok20.dic").is_file()
        assert not (target / "opt/atokx3/sbin/setupatok_deb.sh").exists()
        assert not (target / "opt/atokx3/doc").exists()
        assert not (target / "usr/bin/iiimd").exists()
        assert not (target / "usr/lib/libiiimutils.so.0.0.0").exists()
        assert sha(target / "usr/lib/fcitx5/atokx3.so") == sha(addon)
        assert sha(target / "usr/lib/atokx3/atok-worker") == sha(worker)
        assert (target / "usr/share/fcitx5/addon/atokx3.conf").is_file()
        assert (target / "usr/share/fcitx5/inputmethod/atokx3.conf").is_file()
        assert (target / "usr/share/atokx3/kana-us-mac.xkb").is_file()
        assert sha(target / "usr/lib/atokx3/gtk2/propertyaux-launcher") == sha(bridge / "propertyaux-launcher")
        assert (target / "usr/lib/atokx3/atokx3-tool.py").is_file()
        assert (target / "opt/atokx3/lib/client/xaux/PropertyAux").is_file()
        assert (target / "usr/lib/atokx3/installed-gui.json").is_file()
        for forbidden in ("qt_settings.py", "schema.json", "policy.bin", "launch_fcitx.py"):
            assert not any(path.name == forbidden for path in target.rglob("*")), forbidden
        for name in ("atokx3core.so", "atokx3de.so"):
            staged = target / "opt/atokx3/lib/server" / name
            assert sha(staged) == sha(update / name), f"update overlay mismatch: {name}"
            assert staged.read_bytes() == (base / name).read_bytes(), f"unexpected base delta: {name}"
        manifest = (target / "STAGING-MANIFEST.txt").read_text(encoding="utf-8")
        overlay_names = {line.split()[1] for line in manifest.splitlines() if line.endswith("update-overlay")}
        assert overlay_names == {"opt/atokx3/lib/server/atokx3core.so", "opt/atokx3/lib/server/atokx3de.so"}

        refused = subprocess.run([sys.executable, str(ROOT / "tools/package/stage_runtime.py"),
                                  str(external), str(target), "--addon", str(addon),
                                  "--worker", str(worker), "--with-gtk2", "--propertyaux-bridge", str(bridge)],
                                 text=True, capture_output=True)
        assert refused.returncode == 2
        assert sentinel.read_text(encoding="utf-8") == "must remain unchanged\n"

        help_target = scratch / "stage-help"
        paths = cmake_paths(ROOT / "build")
        help_layout = []
        for option, key in (("--lib-dir", "LIBDIR"), ("--fcitx-addon-dir", "FCITX_ADDON_DIR"),
                            ("--fcitx-data-dir", "FCITX_DATA_DIR"), ("--data-dir", "DATADIR")):
            help_layout.extend((option, paths[key]))
        help_result = subprocess.run([sys.executable, str(ROOT / "tools/package/stage_runtime.py"),
                                      str(external), str(help_target), "--addon", str(addon),
                                      "--worker", str(worker), "--with-gtk2",
                                      "--propertyaux-bridge", str(bridge), "--with-help", *help_layout],
                                     text=True, capture_output=True)
        assert help_result.returncode == 0, help_result.stdout + help_result.stderr
        help_root = external / "root/opt/atokx3/doc/help"
        assert not (help_target / "opt/atokx3/doc").exists()
        for relative in ("help/main.html", "information/license.html"):
            assert sha(help_target / "usr/share/doc/atokx3" / relative) == sha(external / "root/opt/atokx3/doc" / relative)
        opener = help_target / paths["LIBDIR"].lstrip("/") / "atokx3/atokx3-help-opener"
        assert opener.is_file() and opener.stat().st_mode & 0o111
        assert opener.read_bytes() == (ROOT / "tools/package/help_opener.py").read_bytes()
        help_manifest = (help_target / "STAGING-MANIFEST.txt").read_text(encoding="utf-8")
        assert "opt/atokx3/doc/" not in help_manifest
        assert "usr/share/doc/atokx3/help/main.html" in help_manifest
        assert "usr/share/doc/atokx3/information/license.html" in help_manifest
        assert str(pathlib.PurePosixPath(paths["LIBDIR"].lstrip("/")) /
                   "atokx3/atokx3-help-opener") in help_manifest
        assert not any(path.is_symlink() for path in (help_target / "opt/atokx3/doc/help").rglob("*"))
        assert not any(path.is_symlink() for path in (help_target / "usr/share/doc/atokx3").rglob("*"))
        print("PASS isolated stage layout / core+de allowlist / existing /var/run -> /run symlink sentinel")
        print("PASS refuses existing destination without changing staged or sentinel files")
        print("PASS base package has no /var/run payload; update tar has no /var/run entries or links")
        print("PASS dry-run reports exact scoped operations without creating the destination")
        print("PASS external doc/help and fixed opener stage together without symlinks")
        print("PASS one current Fcitx addon bundle and kana layout; removed Qt settings assets are absent")
        print("NOTE supplied base and update core/de files are byte-identical")


if __name__ == "__main__":
    main()
