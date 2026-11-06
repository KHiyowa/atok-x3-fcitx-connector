"""Install command extraction must not absorb runner acceptance policy."""
import ast
import importlib
import importlib.util
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))


class InstalledInstall(unittest.TestCase):
    def setUp(self):
        self.shared = importlib.import_module('installed_stage')
        self.repository = Path('/repository with spaces')
        self.mounts = [('/stage', '/stage', True), ('/scratch', '/scratch', False)]

    def test_install_command_returns_uninterpreted_stdout(self):
        output = 'diagnostic without success marker\n'
        with patch.object(self.shared, 'run_in_controller', return_value=output) as run:
            self.assertIs(self.shared.install_runtime(
                'controller-image', self.mounts, Path('/stage'), Path('/scratch/root'),
                repository_root=self.repository), output)
        run.assert_called_once_with('controller-image', self.mounts, [
            'python3', str(self.repository / 'tools/package/install_system.py'),
            '--root', '/scratch/root', '--stage', '/stage', '--apply'])
        self.assertIs(run.call_args.args[1], self.mounts)

    def test_uninstall_command_returns_uninterpreted_stdout(self):
        output = 'diagnostic without uninstall marker\n'
        with patch.object(self.shared, 'run_in_controller', return_value=output) as run:
            self.assertIs(self.shared.uninstall_runtime(
                'controller-image', self.mounts, Path('/scratch/root'),
                repository_root=self.repository), output)
        run.assert_called_once_with('controller-image', self.mounts, [
            'python3', str(self.repository / 'tools/package/install_system.py'),
            '--root', '/scratch/root', '--uninstall', '--apply'])

    def test_install_and_uninstall_preserve_controller_errors(self):
        for name, args in (('install_runtime', (Path('/stage'), Path('/scratch/root'))),
                           ('uninstall_runtime', (Path('/scratch/root'),))):
            with self.subTest(helper=name):
                failure = RuntimeError('controller failure')
                with patch.object(self.shared, 'run_in_controller', side_effect=failure):
                    with self.assertRaises(RuntimeError) as caught:
                        getattr(self.shared, name)('controller-image', self.mounts, *args,
                                                  repository_root=self.repository)
                self.assertIs(caught.exception, failure)

    def test_both_runners_delegate_commands_but_keep_acceptance(self):
        for name in ('run_installed_gtk2', 'run_installed_dicut'):
            with self.subTest(runner=name):
                path = ROOT / 'tools/probe' / (name + '.py')
                spec = importlib.util.spec_from_file_location(name, path)
                runner = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(runner)
                tree = ast.parse(path.read_text())
                for helper, owner, field, expression in (
                        ('install_runtime', 'main', 'isolated_install_completed',
                         "'PASS installed' in install_log"),
                        ('uninstall_runtime', '_finalize', 'uninstall_completed',
                         "'PASS uninstalled' in uninstall_log")):
                    self.assertIs(getattr(runner, helper), getattr(self.shared, helper))
                    function = next(node for node in tree.body
                                    if isinstance(node, ast.FunctionDef) and node.name == owner)
                    calls = [node for node in ast.walk(function) if isinstance(node, ast.Call)
                             and isinstance(node.func, ast.Name) and node.func.id == helper]
                    self.assertEqual(len(calls), 1)
                    keywords = {keyword.arg: keyword.value for keyword in calls[0].keywords}
                    self.assertEqual(ast.dump(keywords['repository_root']),
                                     ast.dump(ast.Name(id='ROOT', ctx=ast.Load())))
                    expected = ast.dump(ast.parse(expression, mode='eval').body)
                    assignments = [node for node in ast.walk(function)
                                   if isinstance(node, ast.Assign) and any(
                                       isinstance(target, ast.Subscript)
                                       and isinstance(target.value, ast.Name)
                                       and target.value.id == 'summary'
                                       and isinstance(target.slice, ast.Constant)
                                       and target.slice.value == field
                                       for target in node.targets)]
                    self.assertEqual(len(assignments), 1)
                    self.assertEqual(ast.dump(assignments[0].value), expected)

    def test_regression_script_runs_install_contracts(self):
        script = (ROOT / 'tools/docker/check-installer-tests.sh').read_text()
        self.assertIn('test_installed_install*.py', script)


if __name__ == '__main__':
    unittest.main()
