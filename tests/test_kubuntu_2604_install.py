import os
import pathlib
import subprocess
import tempfile
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools/package/install-kubuntu-2604.sh"


def run_plan(*arguments, env=None):
    full_env = os.environ.copy()
    if env:
        full_env.update(env)
    # --plan refuses an existing build output, so keep these checks independent
    # of any build/kubuntu-2604-install left behind by an earlier apply.
    temporary = None
    if not env or "ATOK_BUNDLE_BUILD_DIR" not in env:
        temporary = tempfile.TemporaryDirectory()
        full_env["ATOK_BUNDLE_BUILD_DIR"] = str(pathlib.Path(temporary.name) / "build")
    try:
        return subprocess.run(
            ["sh", str(SCRIPT), "--plan", *arguments],
            text=True,
            capture_output=True,
            check=True,
            env=full_env,
        )
    finally:
        if temporary is not None:
            temporary.cleanup()


class KubuntuInstallerPlanTest(unittest.TestCase):
    def test_plan_is_read_only_and_lists_critical_dependencies(self):
        result = run_plan()
        for item in ("fcitx5", "libpangoxft-1.0-0:i386", "libgtk2.0-0t64:i386",
                     "libpangox-1.0-0_0.0.2-5.1_i386.deb",
                     "0a7c9c4bbe54086ea1d2091673ddad06516a1cc61608f42e69abbc0d93914598",
                     "/etc/ld.so.conf.d/00-legacy-pangox.conf"):
            self.assertIn(item, result.stdout)
        self.assertIn("dry-run", result.stdout.lower())

    def test_plan_does_not_install_libnsl2_i386(self):
        result = run_plan()
        self.assertNotIn("libnsl2:i386", result.stdout)

    def test_plan_does_not_install_unused_i386_packages(self):
        result = run_plan()
        for package in ("libcrypt1:i386", "libpam0g:i386", "libwrap0:i386",
                        "libxml2-16:i386", "libxt6t64:i386", "libxaw7:i386",
                        "libxmu6:i386", "libxpm4:i386", "libxtst6:i386"):
            with self.subTest(package=package):
                self.assertNotIn(package, result.stdout)

    def test_plan_keeps_required_i386_packages(self):
        result = run_plan()
        for package in ("libc6:i386", "libgtk2.0-0t64:i386",
                        "libpango-1.0-0:i386", "libpangoxft-1.0-0:i386",
                        "libx11-6:i386", "libglib2.0-0t64:i386",
                        "libstdc++6:i386", "libgcc-s1:i386"):
            with self.subTest(package=package):
                self.assertIn(package, result.stdout)

    def test_unknown_option_is_rejected(self):
        result = subprocess.run(["sh", str(SCRIPT), "--not-an-option"],
                                text=True, capture_output=True)
        self.assertNotEqual(result.returncode, 0)


class KubuntuInstallerImageSelectionTest(unittest.TestCase):
    def resolve_images(self, version, env_extra=None):
        with tempfile.TemporaryDirectory() as temporary:
            os_release = pathlib.Path(temporary) / "os-release"
            os_release.write_text(
                'ID=kubuntu\nVERSION_ID="%s"\n' % version,
                encoding="utf-8",
            )
            env = os.environ.copy()
            env["ATOK_INSTALLER_TEST_LIBRARY"] = "1"
            if env_extra:
                env.update(env_extra)
            result = subprocess.run(
                ["sh", "-c",
                 '. "$1"; OS_RELEASE=$2; resolve_images; '
                 'printf "%s\\n" "$TEST_IMAGE" "$FCITX_TEST_IMAGE" '
                 '"$DETAIL_VIEWER_IMAGE" "$DETAIL_LAYER_IMAGE"',
                 "sh", str(SCRIPT), str(os_release)],
                text=True, capture_output=True, env=env,
            )
            self.assertEqual(result.returncode, 0, result.stderr)
            return result.stdout.splitlines()

    def test_2604_selects_26_04_images_including_worker_image(self):
        self.assertEqual(self.resolve_images("26.04"), [
            "atok-x3-test:2604",
            "atok-x3-fcitx5:resolute",
            "atok-x3-fcitx5:detail-qt6-cjk",
            "atok-x3-fcitx5:detail-layer-qt6",
        ])

    def test_2610_selects_26_10_images_for_worker_addon_viewer_and_layer(self):
        self.assertEqual(self.resolve_images("26.10"), [
            "atok-x3-test:2610",
            "atok-x3-fcitx5:2610",
            "atok-x3-fcitx5:detail-qt6-cjk-2610",
            "atok-x3-fcitx5:detail-layer-qt6-2610",
        ])

    def test_explicit_overrides_are_used_unchanged(self):
        self.assertEqual(self.resolve_images("26.10", {
            "ATOK_TEST_IMAGE": "custom/worker:9",
            "ATOK_FCITX_TEST_IMAGE": "custom/addon:9",
            "ATOK_DETAIL_VIEWER_IMAGE": "custom/viewer:9",
            "ATOK_DETAIL_LAYER_IMAGE": "custom/layer:9",
        }), [
            "custom/worker:9",
            "custom/addon:9",
            "custom/viewer:9",
            "custom/layer:9",
        ])

    def test_partial_override_keeps_other_host_matched_defaults(self):
        self.assertEqual(self.resolve_images("26.10", {
            "ATOK_DETAIL_LAYER_IMAGE": "custom/layer:9",
        }), [
            "atok-x3-test:2610",
            "atok-x3-fcitx5:2610",
            "atok-x3-fcitx5:detail-qt6-cjk-2610",
            "custom/layer:9",
        ])


class KubuntuInstallerOsTest(unittest.TestCase):
    def run_require_os(self, os_id, version):
        with tempfile.TemporaryDirectory() as temporary:
            os_release = pathlib.Path(temporary) / "os-release"
            os_release.write_text(
                'ID=%s\nVERSION_ID="%s"\n' % (os_id, version),
                encoding="utf-8",
            )
            env = os.environ.copy()
            env["ATOK_INSTALLER_TEST_LIBRARY"] = "1"
            return subprocess.run(
                ["sh", "-c", '. "$1"; OS_RELEASE=$2; require_os',
                 "sh", str(SCRIPT), str(os_release)],
                text=True, capture_output=True, env=env,
            )

    def test_2604_and_2610_are_accepted(self):
        for version in ("26.04", "26.10"):
            with self.subTest(version=version):
                result = self.run_require_os("kubuntu", version)
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_other_versions_and_distributions_are_rejected(self):
        for os_id, version in (("ubuntu", "24.04"),
                               ("kubuntu", "26.11"),
                               ("debian", "26.10")):
            with self.subTest(os_id=os_id, version=version):
                result = self.run_require_os(os_id, version)
                self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    unittest.main()
