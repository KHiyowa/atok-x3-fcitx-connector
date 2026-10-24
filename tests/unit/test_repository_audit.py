"""Keep the diagnostic Dockerfile exception narrow and text-only."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class RepositoryAudit(unittest.TestCase):
    def audit(self, name, content):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            (base/'tools').mkdir()
            shutil.copy2(ROOT/'tools/audit_repository.py', base/'tools/audit_repository.py')
            path = base/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
            subprocess.run(['git', 'init', '-q', str(base)], check=True, capture_output=True)
            subprocess.run(['git', '-C', str(base), 'add', '.'], check=True, capture_output=True)
            return subprocess.run(['python3', str(base/'tools/audit_repository.py')], capture_output=True, text=True)

    def test_named_diagnostic_dockerfile_is_approved(self):
        result = self.audit('tools/docker/propertyaux/diagnostic.Dockerfile', b'FROM local-runtime\n')
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_named_detail_dockerfile_is_approved(self):
        result = self.audit('tools/docker/Dockerfile.detail', b'FROM local-development\n')
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_detail_dockerfile_still_rejects_binary_data(self):
        result = self.audit('tools/docker/Dockerfile.detail', b'\x7fELF\0fixture')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Binary/archive data', result.stderr)

    def test_other_dockerfile_names_are_not_implicitly_approved(self):
        result = self.audit('tools/docker/propertyaux/unapproved.Dockerfile', b'FROM local-runtime\n')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Unapproved file type', result.stderr)

    def test_named_exception_still_rejects_binary_data(self):
        result = self.audit('tools/docker/propertyaux/diagnostic.Dockerfile', b'\x7fELF\0fixture')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Binary/archive data', result.stderr)


if __name__ == '__main__':
    unittest.main()
