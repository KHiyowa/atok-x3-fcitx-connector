"""Shared host-side helpers retain runner APIs and isolation contracts."""
import importlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/probe'))


def load_runner(name):
    spec = importlib.util.spec_from_file_location(name, ROOT / 'tools/probe' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class InstalledCommon(unittest.TestCase):
    def test_evidence_helpers_are_shared_and_reexported(self):
        shared = importlib.import_module('installed_evidence')
        for name in ('run_installed_gtk2', 'run_installed_dicut'):
            runner = load_runner(name)
            for helper in ('atomic_json', 'read_text', 'wait_for'):
                self.assertIs(getattr(runner, helper), getattr(shared, helper))

    def test_atomic_json_and_tolerant_read(self):
        shared = importlib.import_module('installed_evidence')
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'summary.json'
            shared.atomic_json(path, {'text': '辞書'})
            self.assertEqual(json.loads(shared.read_text(path)), {'text': '辞書'})
            self.assertIn('辞書', path.read_text())
            self.assertTrue(path.read_bytes().endswith(b'\n'))
            self.assertEqual(list(Path(directory).iterdir()), [path])
            self.assertEqual(shared.read_text(path.with_name('missing')), '')
            path.write_bytes(b'\xff')
            self.assertEqual(shared.read_text(path), '\ufffd')

    def test_wait_preserves_success_exit_and_timeout(self):
        shared = importlib.import_module('installed_evidence')
        with patch.object(shared.time, 'monotonic', side_effect=[0, 0]):
            shared.wait_for(lambda: True, 1, 'ready')
        process = Mock(returncode=7)
        process.poll.return_value = 7
        with patch.object(shared.time, 'monotonic', side_effect=[0, 0]):
            with self.assertRaisesRegex(RuntimeError, 'container exited 7.*ready; see evidence.log'):
                shared.wait_for(lambda: False, 1, 'ready', 'evidence.log', process)
        with patch.object(shared.time, 'monotonic', side_effect=[0, 2]):
            with self.assertRaisesRegex(TimeoutError, 'timed out waiting for ready; see evidence.log'):
                shared.wait_for(lambda: False, 1, 'ready', 'evidence.log')

    def test_failed_atomic_replace_preserves_previous_evidence(self):
        shared = importlib.import_module('installed_evidence')
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'summary.json'
            path.write_text('previous evidence\n')
            with patch.object(shared.os, 'replace', side_effect=OSError('replace failed')):
                with self.assertRaisesRegex(OSError, 'replace failed'):
                    shared.atomic_json(path, {'new': True})
            self.assertEqual(path.read_text(), 'previous evidence\n')

    def test_container_helpers_remain_available_from_both_runners(self):
        shared = importlib.import_module('installed_container')
        for name in ('run_installed_gtk2', 'run_installed_dicut'):
            runner = load_runner(name)
            for helper in ('controller_mounts', 'run_in_controller', 'docker_exec',
                           'desktop_env', 'parse_install_paths'):
                self.assertIs(getattr(runner, helper), getattr(shared, helper))

    def test_desktop_environment_uses_only_recorded_private_bus(self):
        shared = importlib.import_module('installed_container')
        with tempfile.TemporaryDirectory() as directory:
            private = Path(directory)
            self.assertNotIn('DBUS_SESSION_BUS_ADDRESS', shared.desktop_env(private))
            (private / 'dbus.address').write_text('unix:path=/private/bus\n')
            environment = shared.desktop_env(private)
            self.assertEqual(environment['DBUS_SESSION_BUS_ADDRESS'], 'unix:path=/private/bus')
            self.assertEqual(environment['XDG_RUNTIME_DIR'], '/run/atok')
            self.assertEqual(environment['HOME'], '/home/probe')

    def test_docker_exec_preserves_failure_and_detach_semantics(self):
        shared = importlib.import_module('installed_container')
        result = subprocess.CompletedProcess([], 5, stdout='exec failed')
        with patch.object(shared.subprocess, 'run', return_value=result) as run:
            with self.assertRaisesRegex(RuntimeError, 'docker exec failed'):
                shared.docker_exec('container', ['false'])
            self.assertIs(shared.docker_exec('container', ['false'], check=False), result)
            self.assertIs(shared.docker_exec('container', ['false'], detach=True,
                                            env={'DISPLAY': ':99'}, timeout=19), result)
        self.assertEqual(run.call_args.args[0],
                         ['docker', 'exec', '-d', '-e', 'DISPLAY=:99', 'container', 'false'])
        self.assertEqual(run.call_args.kwargs['timeout'], 19)

    def test_shared_controller_keeps_hardening_and_runner_patchability(self):
        shared = importlib.import_module('installed_container')
        runner = load_runner('run_installed_gtk2')
        self.assertIs(runner.run_in_controller, shared.run_in_controller)
        result = subprocess.CompletedProcess([], 0, stdout='ok')
        with patch.object(runner.subprocess, 'run', return_value=result) as run:
            self.assertEqual(runner.run_in_controller(
                'test-image', [('/repo', '/repo', True), ('/scratch', '/scratch', False)],
                ['python3', 'helper.py'], timeout=31), 'ok')
        argv = run.call_args.args[0]
        for flag in ('--network=none', '--read-only', '--cap-drop=ALL',
                     '--security-opt=no-new-privileges', '--user=1000:1000',
                     '--pids-limit=256', '--memory=2g', '--pull=never'):
            self.assertIn(flag, argv)
        self.assertIn('type=bind,source=/repo,target=/repo,readonly', argv)
        self.assertIn('type=bind,source=/scratch,target=/scratch', argv)
        self.assertEqual(argv[-3:], ['test-image', 'python3', 'helper.py'])
        self.assertEqual(run.call_args.kwargs['timeout'], 31)

    def test_controller_failure_remains_an_error(self):
        shared = importlib.import_module('installed_container')
        with patch.object(shared.subprocess, 'run', return_value=
                          subprocess.CompletedProcess([], 2, stdout='failure detail')):
            with self.assertRaisesRegex(RuntimeError, '(?s)controller command failed.*failure detail'):
                shared.run_in_controller('test-image', [], ['false'])

    def test_docker_regression_runner_includes_shared_and_dicut_contracts(self):
        script = (ROOT / 'tools/docker/check-installer-tests.sh').read_text()
        for pattern in ('test_installed_common*.py', 'test_installed_dicut*.py',
                        'test_installed_gui_lock.py'):
            self.assertIn(pattern, script)

    def test_isolation_wrapper_passes_runner_repository_root(self):
        shared = importlib.import_module('installed_container')
        runner = load_runner('run_installed_gtk2')
        self.assertIs(runner.record_container_isolation, shared.record_container_isolation)
        summary = {}
        with patch.object(runner, 'record_container_isolation') as record:
            runner._record_container_isolation('runtime', summary)
        record.assert_called_once_with('runtime', summary, runner.ROOT)


if __name__ == '__main__':
    unittest.main()
