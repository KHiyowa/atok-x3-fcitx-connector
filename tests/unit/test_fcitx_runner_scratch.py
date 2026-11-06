import pathlib
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]


class FcitxRunnerScratchTest(unittest.TestCase):
    def test_runner_explicitly_mounts_executable_scratch(self):
        runner = (ROOT / "tools/docker/check-fcitx5.sh").read_text()
        self.assertRegex(runner, r"--tmpfs[= ]/tmp:[^\s]*\bexec\b")

    def test_viewer_is_explicitly_enabled(self):
        runner = (ROOT / "tools/docker/run-fcitx5.sh").read_text()
        self.assertIn("-DATOK_BUILD_DETAIL_VIEWER=ON", runner)


if __name__ == "__main__":
    unittest.main()
