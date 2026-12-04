"""Keep protocol build dependencies in the opt-in development image only."""
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[2]


class DetailAnchorBuildContractTest(unittest.TestCase):
    def test_layer_development_image_provides_scanner_and_public_protocol_xml(self):
        text = (ROOT / "tools/docker/Dockerfile.detail").read_text()
        passive = text.split(" AS passive-development\n", 1)[1].split(
            "FROM ${BASE_IMAGE} AS development", 1)[0]
        for package in ("wayland-protocols", "libwayland-bin", "libwayland-dev"):
            self.assertIn(package, passive)
        runtime = text.split(" AS passive-runtime\n", 1)[1].split(
            "FROM ${BASE_IMAGE} AS passive-development", 1)[0]
        self.assertNotIn("wayland-protocols", runtime)
        self.assertNotIn("libwayland-bin", runtime)

    def test_detail_development_base_image_is_selectable(self):
        text = (ROOT / "tools/docker/Dockerfile.detail").read_text()
        self.assertIn("ARG BASE_IMAGE=atok-x3-fcitx5:resolute", text)
        self.assertIn("FROM ${BASE_IMAGE} AS passive-development", text)
        self.assertIn("FROM ${BASE_IMAGE} AS development", text)

    def test_fcitx5_base_image_is_selectable(self):
        text = (ROOT / "tools/docker/fcitx5/Dockerfile").read_text()
        self.assertIn("ARG BASE_IMAGE=ubuntu:26.04", text)
        self.assertIn("FROM ${BASE_IMAGE}", text)

    def test_worker_build_image_base_is_selectable(self):
        text = (ROOT / "tools/docker/Dockerfile").read_text()
        self.assertIn("ARG BASE_IMAGE=ubuntu:26.04", text)
        self.assertIn("FROM ${BASE_IMAGE}", text)
        for package in ("gcc-multilib", "g++-multilib", "python3"):
            self.assertIn(package, text)


if __name__ == "__main__":
    unittest.main()
