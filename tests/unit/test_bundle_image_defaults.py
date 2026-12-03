"""Keep bundle-build defaults matched to the Ubuntu install target."""
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[2]


class BundleImageDefaultsTest(unittest.TestCase):
    def test_bundle_builder_uses_host_matched_ubuntu_images_not_bookworm(self):
        text = (ROOT / "tools/package/build-installer-bundle.sh").read_text()
        self.assertNotIn("atok-x3-test:bookworm", text)
        for expected in (
            "atok-x3-test:2604",
            "atok-x3-test:2610",
            "atok-x3-fcitx5:resolute",
            "atok-x3-fcitx5:2610",
            "atok-x3-fcitx5:detail-layer-qt6-2610",
        ):
            with self.subTest(expected=expected):
                self.assertIn(expected, text)

    def test_installer_selects_host_matched_images_and_keeps_overrides(self):
        text = (ROOT / "tools/package/install-kubuntu-2604.sh").read_text()
        self.assertNotIn("atok-x3-test:bookworm", text)
        for expected in (
            "TEST_IMAGE=${ATOK_TEST_IMAGE:-}",
            "FCITX_TEST_IMAGE=${ATOK_FCITX_TEST_IMAGE:-}",
            "DETAIL_VIEWER_IMAGE=${ATOK_DETAIL_VIEWER_IMAGE:-}",
            "DETAIL_LAYER_IMAGE=${ATOK_DETAIL_LAYER_IMAGE:-}",
            "atok-x3-test:2604",
            "atok-x3-test:2610",
            "atok-x3-fcitx5:detail-layer-qt6-2610",
        ):
            with self.subTest(expected=expected):
                self.assertIn(expected, text)


if __name__ == "__main__":
    unittest.main()
