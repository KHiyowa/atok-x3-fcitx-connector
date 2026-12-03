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
    return subprocess.run(
        ["sh", str(SCRIPT), "--plan", *arguments],
        text=True,
        capture_output=True,
        env=full_env,
    )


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
