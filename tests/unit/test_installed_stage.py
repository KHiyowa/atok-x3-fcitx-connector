"""Installed runners share controller commands, not acceptance decisions."""
import ast
import importlib
import importlib.util
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))


def load_runner(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tools/probe' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class InstalledStage(unittest.TestCase):
    def setUp(self):
        self.shared = importlib.import_module('installed_stage')
        self.repository = Path('/repository with spaces')
        self.mounts = [('/product', '/product', True), ('/scratch', '/scratch', False)]
        self.paths = {'FCITX_ADDON_DIR': '/usr/lib/custom/fcitx5',
                      'FCITX_DATA_DIR': '/usr/share/custom/fcitx5',
                      'LIBDIR': '/usr/lib/custom', 'DATADIR': '/usr/share/custom'}

    def stage(self):
        return self.shared.stage_runtime(
            'controller-image', self.mounts, Path('/product'), Path('/scratch/stage'),
            self.paths, Path('/artifacts/addon.so'), Path('/artifacts/worker'),
            Path('/artifacts/bridge'), repository_root=self.repository)

    def test_stage_command_and_stdout_are_unchanged(self):
        output = 'stage diagnostic without a PASS marker\n'
        with patch.object(self.shared, 'run_in_controller', return_value=output) as run:
            self.assertIs(self.stage(), output)
        run.assert_called_once_with('controller-image', self.mounts, [
            'python3', str(self.repository / 'tools/package/stage_runtime.py'),
            '/product', '/scratch/stage', '--addon', '/artifacts/addon.so',
            '--worker', '/artifacts/worker', '--fcitx-addon-dir', '/usr/lib/custom/fcitx5',
            '--fcitx-data-dir', '/usr/share/custom/fcitx5', '--lib-dir', '/usr/lib/custom',
            '--data-dir', '/usr/share/custom', '--with-gtk2',
            '--propertyaux-bridge', '/artifacts/bridge'])
        self.assertIs(run.call_args.args[1], self.mounts)

    def test_stage_uses_existing_hardened_controller_entrypoint(self):
        container = importlib.import_module('installed_container')
        self.assertIs(self.shared.run_in_controller, container.run_in_controller)

    def test_stage_controller_error_propagates_without_replacement(self):
        failure = RuntimeError('controller failed')
        with patch.object(self.shared, 'run_in_controller', side_effect=failure):
            with self.assertRaises(RuntimeError) as caught:
                self.stage()
        self.assertIs(caught.exception, failure)

    def test_both_runners_use_the_shared_stage_command(self):
        for name in ('run_installed_gtk2', 'run_installed_dicut'):
            with self.subTest(runner=name):
                runner = load_runner(name)
                self.assertIs(runner.stage_runtime, self.shared.stage_runtime)
                tree = ast.parse((ROOT / 'tools/probe' / (name + '.py')).read_text())
                main = next(node for node in tree.body
                            if isinstance(node, ast.FunctionDef) and node.name == 'main')
                calls = [node for node in ast.walk(main) if isinstance(node, ast.Call)
                         and isinstance(node.func, ast.Name) and node.func.id == 'stage_runtime']
                self.assertEqual(len(calls), 1)
                keywords = {keyword.arg: keyword.value for keyword in calls[0].keywords}
                self.assertIsInstance(keywords['repository_root'], ast.Name)
                self.assertEqual(keywords['repository_root'].id, 'ROOT')

    def test_shared_commands_do_not_own_scratch_or_acceptance(self):
        tree = ast.parse(Path(self.shared.__file__).read_text())
        strings = [node.value for node in ast.walk(tree)
                   if isinstance(node, ast.Constant) and isinstance(node.value, str)]
        for forbidden in ('stage.log', 'install.log', 'uninstall.log',
                          'isolated_install_completed', 'fresh_store_absent_before_runtime'):
            self.assertNotIn(forbidden, strings)
        calls = [node.func for node in ast.walk(tree) if isinstance(node, ast.Call)]
        self.assertFalse(any(isinstance(node, ast.Attribute) and
                             node.attr in {'mkdir', 'mkdtemp', 'write_text', 'unlink', 'rmtree'}
                             for node in calls))

    def test_regression_script_runs_stage_contracts(self):
        script = (ROOT / 'tools/docker/check-installer-tests.sh').read_text()
        self.assertIn('test_installed_stage*.py', script)


if __name__ == '__main__':
    unittest.main()
