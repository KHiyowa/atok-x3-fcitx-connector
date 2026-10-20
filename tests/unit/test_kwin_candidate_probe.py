"""Read-only KWin geometry probe contract; JS mock test runs when Node is present."""
from pathlib import Path
import ast
import shutil
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[2]
PROBE = ROOT / 'tools/probe/kwin_candidate_geometry.js'


class KWinCandidateProbe(unittest.TestCase):
    def setUp(self):
        self.assertTrue(PROBE.is_file(), 'missing read-only KWin geometry probe')

    def test_no_private_content_or_desktop_mutation(self):
        source = PROBE.read_text()
        for forbidden in ('.caption', '.resourceClass', '.resourceName', '.pid',
                          '.internalId', 'callDBus(', 'registerShortcut(',
                          'moveResize(', 'setGeometry(', 'workspace.activeWindow =',
                          'workspace.activeClient ='):
            self.assertNotIn(forbidden, source)

    def test_lifecycle_and_privacy_in_mock_workspace(self):
        node = shutil.which('node') or shutil.which('nodejs')
        if not node:
            self.skipTest('Node mock runtime is provided by the Docker probe-test target')
        subprocess.run([node, str(ROOT / 'tests/probe/test_kwin_candidate_geometry.js')],
                       cwd=ROOT, check=True, timeout=20)

    def test_audit_explicitly_allows_only_the_probe_files(self):
        tree = ast.parse((ROOT / 'tools/audit_repository.py').read_text())
        sets = {target.id: ast.literal_eval(statement.value)
                for statement in tree.body if isinstance(statement, ast.Assign)
                for target in statement.targets
                if isinstance(target, ast.Name) and target.id in ('allowed', 'special')}
        self.assertNotIn('.js', sets['allowed'])
        self.assertTrue({'tools/probe/kwin_candidate_geometry.js',
                         'tests/probe/test_kwin_candidate_geometry.js',
                         'tools/docker/Dockerfile.kwin-probe'} <= sets['special'])


if __name__ == '__main__':
    unittest.main()
