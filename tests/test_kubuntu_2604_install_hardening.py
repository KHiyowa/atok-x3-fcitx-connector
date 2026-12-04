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
    # --plan refuses an existing build output, so keep the tests independent of
    # any build/kubuntu-2604-install left behind by an earlier apply.
    temporary = None
    if not env or "ATOK_BUNDLE_BUILD_DIR" not in env:
        temporary = tempfile.TemporaryDirectory()
        full_env["ATOK_BUNDLE_BUILD_DIR"] = str(pathlib.Path(temporary.name) / "build")
    try:
        return subprocess.run(
            ["sh", str(SCRIPT), "--plan", *arguments],
            text=True,
            capture_output=True,
            env=full_env,
        )
    finally:
        if temporary is not None:
            temporary.cleanup()


class KubuntuInstallerPathTest(unittest.TestCase):
    def _assets(self, directory):
        assets = pathlib.Path(directory) / "assets"
        (assets / "ATOKX3").mkdir(parents=True)
        (assets / "atokx3up2").mkdir()
        return assets

    def test_build_output_beside_products_under_assets_parent_is_accepted(self):
        with tempfile.TemporaryDirectory() as temporary:
            assets = self._assets(temporary)
            build = assets / "build-output"
            result = run_plan(env={
                "ATOK_ASSETS_ROOT": str(assets),
                "ATOK_BUNDLE_BUILD_DIR": str(build),
            })
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn(str(build), result.stdout)
            self.assertIn("new directory", result.stdout)
            self.assertFalse(build.exists(), "plan must not create the build directory")

    def test_product_and_build_paths_with_spaces_are_preserved(self):
        with tempfile.TemporaryDirectory(prefix="atok assets ") as temporary:
            assets = self._assets(temporary)
            build = pathlib.Path(temporary) / "fresh build output"
            result = run_plan(env={
                "ATOK_ASSETS_ROOT": str(assets),
                "ATOK_BUNDLE_BUILD_DIR": str(build),
            })
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn(str(assets / "ATOKX3"), result.stdout)
            self.assertIn(str(build), result.stdout)
            self.assertFalse(build.exists())

    def test_existing_build_output_is_rejected_without_touching_it(self):
        with tempfile.TemporaryDirectory() as temporary:
            assets = self._assets(temporary)
            build = pathlib.Path(temporary) / "existing-output"
            build.mkdir()
            (build / "marker").write_text("keep", encoding="utf-8")
            result = run_plan(env={
                "ATOK_ASSETS_ROOT": str(assets),
                "ATOK_BUNDLE_BUILD_DIR": str(build),
            })
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("new, not-yet-existing directory", result.stderr)
            self.assertEqual((build / "marker").read_text(encoding="utf-8"), "keep")

    def test_build_output_inside_a_product_directory_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            assets = self._assets(temporary)
            build = assets / "ATOKX3" / "nested-build"
            result = run_plan(env={
                "ATOK_ASSETS_ROOT": str(assets),
                "ATOK_BUNDLE_BUILD_DIR": str(build),
            })
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("must not overlap a product directory", result.stderr)
            self.assertFalse(build.exists())

    def test_duplicate_product_directories_are_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            assets = self._assets(temporary)
            (assets / "atokx3up2").rmdir()
            (assets / "atokx3up2").symlink_to("ATOKX3", target_is_directory=True)
            result = run_plan(env={
                "ATOK_ASSETS_ROOT": str(assets),
                "ATOK_BUNDLE_BUILD_DIR": str(pathlib.Path(temporary) / "new-build"),
            })
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("same product directory", result.stderr)


class KubuntuInstallerProfileTest(unittest.TestCase):
    def _plan_with_fresh_build(self, *arguments, env=None):
        with tempfile.TemporaryDirectory() as temporary:
            full_env = {"ATOK_BUNDLE_BUILD_DIR": str(pathlib.Path(temporary) / "build")}
            if env:
                full_env.update(env)
            return run_plan(*arguments, env=full_env)

    def test_default_profile_includes_viewer_and_kwin_placement(self):
        with tempfile.TemporaryDirectory() as temporary:
            result = run_plan(env={"ATOK_BUNDLE_BUILD_DIR": str(pathlib.Path(temporary) / "build")})
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("Detail profile: viewer=1 layer-shell=1 kwin-placement=1", result.stdout)
            self.assertIn("ATOK_BUILD_DETAIL_KWIN_PLACEMENT=1", result.stdout)

    def test_with_detail_viewer_selects_the_viewer_only_profile(self):
        result = self._plan_with_fresh_build("--with-detail-viewer")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=0 kwin-placement=0", result.stdout)
        self.assertIn(
            "ATOK_BUILD_DETAIL_VIEWER=1 ATOK_BUILD_DETAIL_LAYER_SHELL=0 "
            "ATOK_BUILD_DETAIL_KWIN_PLACEMENT=0",
            result.stdout,
        )

    def test_without_kwin_placement_keeps_the_viewer_and_layer_shell(self):
        result = self._plan_with_fresh_build("--without-kwin-placement")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=1 kwin-placement=0", result.stdout)
        self.assertIn(
            "ATOK_BUILD_DETAIL_VIEWER=1 ATOK_BUILD_DETAIL_LAYER_SHELL=1 "
            "ATOK_BUILD_DETAIL_KWIN_PLACEMENT=0",
            result.stdout,
        )

    def test_without_layer_shell_keeps_the_viewer_only(self):
        result = self._plan_with_fresh_build("--without-layer-shell")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=0 kwin-placement=0", result.stdout)

    def test_without_detail_viewer_disables_every_dependent_feature(self):
        result = self._plan_with_fresh_build("--without-detail-viewer")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=0 layer-shell=0 kwin-placement=0", result.stdout)
        self.assertIn(
            "ATOK_BUILD_DETAIL_VIEWER=0 ATOK_BUILD_DETAIL_LAYER_SHELL=0 "
            "ATOK_BUILD_DETAIL_KWIN_PLACEMENT=0",
            result.stdout,
        )

    def test_environment_layer_shell_selects_the_same_profile_as_the_option(self):
        result = self._plan_with_fresh_build(env={"ATOK_WITH_LAYER_SHELL": "1"})
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=1 kwin-placement=0", result.stdout)

    def test_environment_detail_viewer_selects_the_viewer_only_profile(self):
        result = self._plan_with_fresh_build(env={"ATOK_WITH_DETAIL_VIEWER": "1"})
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=0 kwin-placement=0", result.stdout)

    def test_environment_kwin_opt_out_keeps_the_lower_levels(self):
        result = self._plan_with_fresh_build(env={"ATOK_WITH_KWIN_PLACEMENT": "0"})
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=1 kwin-placement=0", result.stdout)

    def test_command_line_profile_overrides_environment_opt_out(self):
        result = self._plan_with_fresh_build(
            "--with-layer-shell",
            env={"ATOK_WITH_DETAIL_VIEWER": "0"},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=1 kwin-placement=0", result.stdout)

    def test_invalid_environment_profile_value_is_rejected(self):
        result = self._plan_with_fresh_build(env={"ATOK_WITH_LAYER_SHELL": "yes"})
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("must be 0 or 1", result.stderr)

    def test_plan_documents_default_profile_and_compositor_fallbacks(self):
        result = self._plan_with_fresh_build()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail window compositor requirements:", result.stdout)
        self.assertIn("zwlr_layer_shell_v1", result.stdout)
        self.assertIn("org.kde.KWin", result.stdout)
        self.assertIn("fails closed", result.stdout)
        self.assertIn("--without-kwin-placement", result.stdout)
        self.assertIn("The default viewer + layer-shell + KWin profile inspects", result.stdout)
        self.assertIn("The separate detail viewer image is used only by the", result.stdout)

    def test_help_documents_the_default_and_explicit_opt_outs(self):
        result = subprocess.run(
            ["sh", str(SCRIPT), "--help"],
            text=True,
            capture_output=True,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        for expected in (
            "--without-detail-viewer",
            "--without-layer-shell",
            "--without-kwin-placement",
            "ATOK_WITH_DETAIL_VIEWER=1|0",
            "ATOK_WITH_LAYER_SHELL=1|0",
            "ATOK_WITH_KWIN_PLACEMENT=1|0",
            "This is the default.",
        ):
            with self.subTest(expected=expected):
                self.assertIn(expected, result.stdout)

    def test_layer_and_kwin_profiles_are_selectable_and_documented(self):
        result = run_plan("--with-kwin-placement")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=1 kwin-placement=1", result.stdout)
        self.assertIn("ATOK_BUILD_DETAIL_VIEWER=1", result.stdout)
        self.assertIn("ATOK_BUILD_DETAIL_LAYER_SHELL=1", result.stdout)
        self.assertIn("ATOK_BUILD_DETAIL_KWIN_PLACEMENT=1", result.stdout)
        self.assertIn("liblayershellqtinterface6", result.stdout)
        self.assertIn("atok-x3-fcitx5:detail-layer-qt6", result.stdout)
        self.assertIn(
            "-f tools/docker/Dockerfile.detail --target passive-development",
            result.stdout,
        )

    def test_layer_shell_implies_the_viewer(self):
        result = run_plan("--with-layer-shell")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Detail profile: viewer=1 layer-shell=1 kwin-placement=0", result.stdout)

    def test_plan_documents_both_host_matched_image_sets(self):
        result = run_plan()
        self.assertEqual(result.returncode, 0, result.stderr)
        for expected in (
            "--build-arg BASE_IMAGE=ubuntu:26.04 -t atok-x3-test:2604",
            "--build-arg BASE_IMAGE=ubuntu:26.10 -t atok-x3-test:2610",
            "--build-arg BASE_IMAGE=ubuntu:26.10 -t atok-x3-fcitx5:2610",
            "-t atok-x3-fcitx5:detail-qt6-cjk-2610 tools/docker",
            "-t atok-x3-fcitx5:detail-layer-qt6-2610 tools/docker",
        ):
            with self.subTest(expected=expected):
                self.assertIn(expected, result.stdout)
        self.assertNotIn("Defaults are atok-x3-test:bookworm", result.stdout)

    def test_plan_reports_selected_images_for_the_host(self):
        result = run_plan()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Build images (host-matched; explicit ATOK_*_IMAGE wins):", result.stdout)
        self.assertIn("worker/build controller:", result.stdout)


class KubuntuInstallerPangoTest(unittest.TestCase):
    def test_plan_stages_only_the_current_environment_two_files(self):
        result = run_plan()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("Staged files (exactly 2", result.stdout)
        self.assertIn(
            "/legacy/usr/lib/i386-linux-gnu/libpangox-1.0.so.0.0.0",
            result.stdout,
        )
        self.assertIn(
            "/legacy/usr/lib/i386-linux-gnu/libpangox-1.0.so.0 -> libpangox-1.0.so.0.0.0",
            result.stdout,
        )
        self.assertNotIn("usr/share/doc", result.stdout)


if __name__ == "__main__":
    unittest.main()
