import os
import pathlib
import subprocess
import tempfile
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

    def test_plan_does_not_install_libnsl2_i386(self):
        result = subprocess.run(["sh", str(SCRIPT), "--plan"], text=True,
                                capture_output=True, check=True)
        self.assertNotIn("libnsl2:i386", result.stdout)

    def test_plan_does_not_install_unused_i386_packages(self):
        result = subprocess.run(["sh", str(SCRIPT), "--plan"], text=True,
                                capture_output=True, check=True)
        for package in ("libcrypt1:i386", "libpam0g:i386", "libwrap0:i386",
                        "libxml2-16:i386", "libxt6t64:i386", "libxaw7:i386",
                        "libxmu6:i386", "libxpm4:i386", "libxtst6:i386"):
            with self.subTest(package=package):
                self.assertNotIn(package, result.stdout)

    def test_plan_keeps_required_i386_packages(self):
        result = subprocess.run(["sh", str(SCRIPT), "--plan"], text=True,
                                capture_output=True, check=True)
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
