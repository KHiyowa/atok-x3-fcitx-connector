"""Installed GTK2 runner: controller isolation and evidence helpers."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    'run_installed_gtk2', ROOT / 'tools/probe/run_installed_gtk2.py')
runner = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(runner)


class InstalledGtk2Controller(unittest.TestCase):
    def test_controller_mounts_deduplicates_covered_artifacts(self):
        with tempfile.TemporaryDirectory(prefix='gtk2-controller-') as temporary:
            base = Path(temporary)
            repo = base / 'repo'
            external = base / 'external'
            workroot = base / 'workroot'
            for path in (repo, external, workroot):
                path.mkdir()
            artifact_dir = repo / 'build/fcitx5'
            artifact_dir.mkdir(parents=True)

            mounts = runner.controller_mounts([
                (str(repo), True), (str(external), True),
                (str(artifact_dir), True), (str(workroot), False)])

            targets = [target for _, target, _ in mounts]
            # The artifact directory lives inside the repository mount, so it
            # must not be mounted a second time at the same absolute path.
            self.assertNotIn(str(artifact_dir), targets)
            self.assertIn(str(repo), targets)
            self.assertIn(str(external), targets)
            self.assertIn(str(workroot), targets)
            for source, target, _ in mounts:
                self.assertEqual(source, target)
                self.assertTrue(target.startswith('/'))
            readonly = {target: ro for _, target, ro in mounts}
            self.assertTrue(readonly[str(repo)])
            self.assertTrue(readonly[str(external)])
            self.assertFalse(readonly[str(workroot)])

    def test_controller_mounts_keeps_workroot_writable_when_nested(self):
        with tempfile.TemporaryDirectory(prefix='gtk2-controller-') as temporary:
            base = Path(temporary)
            workroot = base / 'scratch'
            nested = workroot / 'install-root'
            nested.mkdir(parents=True)
            mounts = runner.controller_mounts([(str(workroot), False), (str(nested), False)])
            targets = [target for _, target, _ in mounts]
            self.assertEqual(targets, [str(workroot)])

    def test_read_entry_text_requires_a_json_text_object(self):
        self.assertEqual(runner.read_entry_text({'entry_text_after_gui': '{"text":"亜"}'}), '亜')
        self.assertIsNone(runner.read_entry_text({'entry_text_after_gui': '{}'}))
        self.assertIsNone(runner.read_entry_text({'entry_text_after_gui': 'not json'}))
        self.assertIsNone(runner.read_entry_text({}))

    def test_bootstrap_keeps_distro_standard_addon_discovery(self):
        # The product addon must be discovered through Fcitx's own distro
        # search paths, never through a probe-injected FCITX_ADDON_DIRS.
        script = runner.bootstrap_script()
        self.assertNotIn('FCITX_ADDON_DIRS', script)
        self.assertIn('fcitx5 --replace', script)

    def test_run_in_controller_hardens_and_keeps_absolute_paths(self):
        captured = {}

        class FakeResult:
            returncode = 0
            stdout = 'ok'

        def fake_run(argv, **kwargs):
            captured['argv'] = argv
            return FakeResult()

        original = runner.subprocess.run
        runner.subprocess.run = fake_run
        try:
            mounts = runner.controller_mounts([('/tmp/opencode/scratch', False)])
            runner.run_in_controller('atok-x3-test:bookworm', mounts,
                                     ['python3', 'tools/package/install_system.py'])
        finally:
            runner.subprocess.run = original
        argv = captured['argv']
        self.assertIn('--network=none', argv)
        self.assertIn('--read-only', argv)
        self.assertIn('--cap-drop=ALL', argv)
        self.assertIn('--user=1000:1000', argv)
        self.assertIn('type=bind,source=/tmp/opencode/scratch,target=/tmp/opencode/scratch',
                      argv)
        self.assertEqual(argv[-3:], ['atok-x3-test:bookworm', 'python3',
                                     'tools/package/install_system.py'])


if __name__ == '__main__':
    unittest.main()
