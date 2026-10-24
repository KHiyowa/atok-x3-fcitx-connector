"""The KWin probe JavaScript and Dockerfile are named text-only exceptions."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
APPROVED = (
    'tools/probe/kwin_candidate_geometry.js',
    'tests/probe/test_kwin_candidate_geometry.js',
    'tools/docker/Dockerfile.kwin-probe',
)


class KWinProbeRepositoryAudit(unittest.TestCase):
    def audit(self, files):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            (base/'tools').mkdir()
            shutil.copy2(ROOT/'tools/audit_repository.py', base/'tools/audit_repository.py')
            for name, content in files.items():
                path = base/name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(content)
            subprocess.run(['git', 'init', '-q', str(base)], check=True, capture_output=True)
            subprocess.run(['git', '-C', str(base), 'add', '.'], check=True, capture_output=True)
            return subprocess.run(['python3', str(base/'tools/audit_repository.py')],
                                  capture_output=True, text=True)

    def test_named_probe_js_and_dockerfile_are_approved(self):
        result = self.audit({name: b'// text fixture\n' for name in APPROVED})
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_other_javascript_is_not_implicitly_approved(self):
        result = self.audit({'tools/probe/other.js': b'// text fixture\n'})
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Unapproved file type', result.stderr)

    def test_other_kwin_dockerfile_name_is_not_implicitly_approved(self):
        result = self.audit({'tools/docker/Dockerfile.kwin-probe-other': b'FROM local-runtime\n'})
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Unapproved file type', result.stderr)

    def test_approved_probe_js_still_rejects_binary_data(self):
        result = self.audit({'tools/probe/kwin_candidate_geometry.js': b'\x7fELF\0fixture'})
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Binary/archive data', result.stderr)


if __name__ == '__main__':
    unittest.main()
