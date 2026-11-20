"""The ordinary connector Docker check must disclose its separate CTest suite."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class StandardDockerCTestNotice(unittest.TestCase):
    def test_check_runner_names_separate_ctest_command_and_scope(self):
        source = (ROOT / "tools/docker/check.sh").read_text()
        self.assertIn("check-fcitx5.sh", source)
        self.assertIn("CTest", source)
        self.assertIn("IIIMF-dependent adapter/host", source)


if __name__ == "__main__":
    unittest.main()
