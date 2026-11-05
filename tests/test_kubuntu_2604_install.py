import pathlib
import subprocess
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools/package/install-kubuntu-2604.sh"


class KubuntuInstallerPlanTest(unittest.TestCase):
    def test_plan_is_read_only_and_lists_critical_dependencies(self):
        result = subprocess.run(["sh", str(SCRIPT), "--plan"], text=True,
                                capture_output=True, check=True)
        for item in ("fcitx5", "libpangoxft-1.0-0:i386", "libgtk2.0-0t64:i386",
                     "libpangox-1.0-0_0.0.2-5.1_i386.deb",
                     "0a7c9c4bbe54086ea1d2091673ddad06516a1cc61608f42e69abbc0d93914598",
                     "/etc/ld.so.conf.d/00-legacy-pangox.conf"):
            self.assertIn(item, result.stdout)
        self.assertIn("dry-run", result.stdout.lower())

    def test_unknown_option_is_rejected(self):
        result = subprocess.run(["sh", str(SCRIPT), "--not-an-option"],
                                text=True, capture_output=True)
        self.assertNotEqual(result.returncode, 0)


if __name__ == "__main__":
    unittest.main()
