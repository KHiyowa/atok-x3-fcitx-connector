"""Keep the diagnostic Dockerfile exception narrow and text-only."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
PANEL_FILES = (
    'tools/probe/CMakeLists.txt',
    'tools/probe/kwin_panel_observer.js',
    'tools/probe/kwin_panel_move_once.js',
    'tests/probe/test_kwin_panel_observer.js',
    'tools/docker/Dockerfile.kwin-isolated',
)


class RepositoryAudit(unittest.TestCase):
    def audit(self, name, content, working_tree=False):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            (base/'tools').mkdir()
            shutil.copy2(ROOT/'tools/audit_repository.py', base/'tools/audit_repository.py')
            path = base/name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
            subprocess.run(['git', 'init', '-q', str(base)], check=True, capture_output=True)
            subprocess.run(['git', '-C', str(base), 'add', '.'], check=True, capture_output=True)
            command = ['python3', str(base/'tools/audit_repository.py')]
            if working_tree:
                command.append('--working-tree')
            return subprocess.run(command, capture_output=True, text=True)

    def test_isolated_panel_files_are_approved_in_both_modes(self):
        for name in PANEL_FILES:
            for working_tree in (False, True):
                with self.subTest(name=name, working_tree=working_tree):
                    result = self.audit(name, b'fixture text\n', working_tree)
                    self.assertEqual(result.returncode, 0, result.stderr)

    def test_similar_names_are_not_approved(self):
        for name in ('tools/probe/kwin_panel_other.js',
                     'tools/docker/Dockerfile.kwin-isolated-other',
                     'tools/probe/nested/CMakeLists.txt',
                     'tools/probe/kwin_panel_observer.js.bak'):
            with self.subTest(name=name):
                result = self.audit(name, b'fixture text\n', True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('Unapproved file type', result.stderr)

    def test_panel_exceptions_do_not_bypass_content_checks(self):
        cases = ((b'\x7fELF\0fixture', 'Binary/archive data'),
                 (b'PK\x03\x04fixture', 'Binary/archive data'),
                 (b'\xff', 'Not UTF8 text'),
                 (b'-----BEGIN OPENSSH PRIVATE KEY-----\n', 'Private key'))
        for name in PANEL_FILES:
            for content, error in cases:
                for working_tree in (False, True):
                    with self.subTest(name=name, error=error, working_tree=working_tree):
                        result = self.audit(name, content, working_tree)
                        self.assertNotEqual(result.returncode, 0)
                        self.assertIn(error, result.stderr)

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

    def test_root_license_is_approved_in_both_modes(self):
        for working_tree in (False, True):
            with self.subTest(working_tree=working_tree):
                result = self.audit('LICENSE', b'MIT License\n', working_tree)
                self.assertEqual(result.returncode, 0, result.stderr)

    def test_license_exception_is_root_only(self):
        for name in ('docs/LICENSE', 'tools/LICENSE', 'LICENSE.bak', 'LICENSE.txt'):
            with self.subTest(name=name):
                result = self.audit(name, b'MIT License\n', True)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('Unapproved file type', result.stderr)

    def test_license_exception_does_not_bypass_content_checks(self):
        cases = ((b'\x7fELF\0fixture', 'Binary/archive data'),
                 (b'PK\x03\x04fixture', 'Binary/archive data'),
                 (b'\xff', 'Not UTF8 text'),
                 (b'-----BEGIN OPENSSH PRIVATE KEY-----\n', 'Private key'))
        for content, error in cases:
            for working_tree in (False, True):
                with self.subTest(error=error, working_tree=working_tree):
                    result = self.audit('LICENSE', content, working_tree)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn(error, result.stderr)


if __name__ == '__main__':
    unittest.main()
