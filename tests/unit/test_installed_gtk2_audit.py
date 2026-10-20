"""The installed-GUI runtime Dockerfile is source, not a bundled runtime."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class InstalledGtk2Audit(unittest.TestCase):
    def test_exact_dockerfile_allowed_but_binary_payload_still_rejected(self):
        with tempfile.TemporaryDirectory(prefix='gtk2-audit-') as temporary:
            root = Path(temporary)
            tools = root / 'tools'
            tools.mkdir()
            auditor = tools / 'audit_repository.py'
            shutil.copyfile(ROOT / 'tools/audit_repository.py', auditor)
            source = tools / 'docker/installed-gtk2/Dockerfile'
            source.parent.mkdir(parents=True)
            source.write_text('FROM scratch\n')
            subprocess.run(['git', 'init', '-q', str(root)], check=True)
            subprocess.run(['git', '-C', str(root), 'add', 'tools'], check=True)
            result = subprocess.run([sys.executable, str(auditor)], text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            source.write_bytes(b'\x7fELF\x00not-allowed')
            subprocess.run(['git', '-C', str(root), 'add', 'tools'], check=True)
            result = subprocess.run([sys.executable, str(auditor)], text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('Binary/archive data', result.stderr + result.stdout)


if __name__ == '__main__':
    unittest.main()
