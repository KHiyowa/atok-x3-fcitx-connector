"""Keep protocol build dependencies in the opt-in development image only."""
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[2]


class DetailAnchorBuildContractTest(unittest.TestCase):
    def test_layer_development_image_provides_scanner_and_public_protocol_xml(self):
        text = (ROOT / "tools/docker/Dockerfile.detail").read_text()
        passive = text.split(" AS passive-development\n", 1)[1].split(
            "FROM atok-x3-fcitx5:resolute AS development", 1)[0]
        for package in ("wayland-protocols", "libwayland-bin", "libwayland-dev"):
            self.assertIn(package, passive)
        runtime = text.split(" AS passive-runtime\n", 1)[1].split(
            "FROM atok-x3-fcitx5:resolute AS passive-development", 1)[0]
        self.assertNotIn("wayland-protocols", runtime)
        self.assertNotIn("libwayland-bin", runtime)


if __name__ == "__main__":
    unittest.main()
