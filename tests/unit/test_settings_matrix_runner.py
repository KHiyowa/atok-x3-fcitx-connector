"""Audit sequencing must not turn direct IPC checks into GUI success claims."""
import importlib.util
import pathlib
import json
import tempfile
import unittest
from unittest import mock

PATH = pathlib.Path(__file__).resolve().parents[2] / 'tools/probe/run_settings_matrix.py'


def load():
    spec = importlib.util.spec_from_file_location('run_settings_matrix', PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class Backend:
    def __init__(self, fail=None):
        self.value = 'First'
        self.events = []
        self.fail = fail

    def read(self, item):
        self.events.append('read')
        return self.value

    def save(self, item, value):
        self.events.append('save')
        if self.fail == 'save':
            raise RuntimeError('observed transport rejection')
        self.value = value
        return True

    def reopen(self):
        self.events.append('reopen')

    def restart(self):
        self.events.append('restart')
        if self.fail == 'restart':
            self.value = 'First'


class SettingsMatrixRunnerTest(unittest.TestCase):
    def test_output_root_override_cannot_escape_approved_scratch(self):
        with self.assertRaises(SystemExit):
            load()._resolve_output('/var/tmp/not-approved-settings-audit', '/var/tmp')

    def test_cli_rejects_scratch_outside_approved_root_without_creating_it(self):
        module = load()
        pathlib.Path('/tmp/opencode').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir='/tmp/opencode') as approved, \
                tempfile.TemporaryDirectory(dir='/tmp') as outside:
            root = pathlib.Path(approved)
            schema = root / 'schema.json'
            schema.write_text('{"items": []}')
            invalid = pathlib.Path(outside) / 'must-not-be-created'
            with self.assertRaises(SystemExit):
                module.main(['--isolated', '--schema', str(schema), '--worker-binary', '/synthetic/worker',
                             '--output-dir', str(root / 'output'), '--scratch', str(invalid)])
            self.assertFalse(invalid.exists())

    def test_nonzero_worker_shutdown_is_not_silently_a_clean_restart(self):
        module = load()
        backend = module.WorkerBackend('/synthetic/worker', '/synthetic/store', '/synthetic/scratch')
        process = mock.Mock()
        process.wait.return_value = 7
        backend.process = process
        with self.assertRaises(RuntimeError):
            backend.close()

    def test_graceful_shutdown_request_failure_is_not_a_clean_restart(self):
        module = load()
        backend = module.WorkerBackend('/synthetic/worker', '/synthetic/store', '/synthetic/scratch')
        backend.process = mock.Mock()
        backend.process.wait.return_value = 0
        backend.client = mock.Mock()
        backend.client.request.side_effect = RuntimeError('STOP not acknowledged')
        backend.session = 2
        with self.assertRaises(RuntimeError):
            backend.close()

    def test_profile_readback_must_match_requested_section_and_key(self):
        module = load()
        backend = module.WorkerBackend('/synthetic/worker', '/synthetic/store', '/synthetic/scratch')
        backend.client = mock.Mock()
        backend.session = 2
        with mock.patch.object(module, 'get', return_value=([], ['Other', 'Wrong', 'Second'])):
            with self.assertRaises((RuntimeError, ValueError)):
                backend.read(dict(section='General', key='Choice'))

    def test_cli_repeated_runs_never_reuse_a_store(self):
        module = load()
        pathlib.Path('/tmp/opencode').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir='/tmp/opencode') as temporary:
            root = pathlib.Path(temporary)
            schema = root / 'schema.json'
            schema.write_text(json.dumps({'items': [dict(id='demo:0', section='General', key='Choice',
                codec=2, enum=[dict(value=0, label='First'), dict(value=1, label='Second')])]}))
            stores = []

            class FakeBackend(Backend):
                def __init__(self, worker, store, scratch, **kwargs):
                    super().__init__()
                    stores.append(pathlib.Path(store).resolve())
                    self.log_path = root / 'absent.log'

                def start(self):
                    pass

                def close(self):
                    pass

            with mock.patch.object(module, 'WorkerBackend', FakeBackend):
                for number in range(2):
                    module.main(['--isolated', '--schema', str(schema), '--worker-binary', '/synthetic/worker',
                                 '--output-dir', str(root / f'output-{number}'), '--scratch', str(root / 'scratch')])
            self.assertEqual(len(stores), 2)
            self.assertNotEqual(stores[0], stores[1], 'fresh-store audit reused a previous case store')

    def test_order_and_separate_restart_read(self):
        backend = Backend()
        row = load().run_case(backend, dict(id='demo', section='General', key='Choice'), 'Second')
        self.assertEqual(backend.events, ['read', 'save', 'read', 'reopen', 'read', 'restart', 'read'])
        self.assertEqual(row['persistence'], 'passed')
        self.assertEqual(row['effect'], 'unverified')
        self.assertEqual(row['gui'], 'unverified')
        self.assertEqual(row['observation']['baseline'], 'First')
        self.assertEqual(row['observation']['restarted'], 'Second')

    def test_transport_rejection_retains_identity_and_evidence(self):
        backend = Backend(fail='save')
        row = load().run_case(backend, dict(id='demo', section='General', key='Choice'), 'Second')
        self.assertEqual(row['id'], 'demo')
        self.assertEqual(row['persistence'], 'failed')
        self.assertEqual(row['failed_phase'], 'save')
        self.assertIn('observed transport rejection', row['error'])
        self.assertEqual(backend.events, ['read', 'save'])

    def test_restart_loss_is_not_success(self):
        row = load().run_case(Backend(fail='restart'), dict(id='demo'), 'Second')
        self.assertEqual(row['persistence'], 'failed')
        self.assertEqual(row['failed_phase'], 'restart')

    def test_noop_target_is_not_saved_or_counted_as_pass(self):
        backend = Backend()
        row = load().run_case(backend, dict(id='demo'), 'First')
        self.assertEqual(backend.events, ['read'])
        self.assertEqual(row['persistence'], 'unverified')

    def test_unreadable_baseline_is_not_a_save_failure(self):
        class Unreadable(Backend):
            def read(self, item):
                raise RuntimeError('query rejected')
        row = load().run_case(Unreadable(), dict(id='demo'), 'Second')
        self.assertEqual(row['persistence'], 'unverified')
        self.assertEqual(row['failed_phase'], 'baseline')
        self.assertIn('query rejected', row['error'])

    def test_reopen_exception_is_not_restart_evidence(self):
        class NoReopen(Backend):
            def reopen(self):
                raise RuntimeError('role recreation rejected')
        row = load().run_case(NoReopen(), dict(id='demo'), 'Second')
        self.assertEqual(row['failed_phase'], 'reopen')
        self.assertNotIn('restarted', row['observation'])

    def test_false_ack_stops_without_claiming_readback(self):
        class Rejected(Backend):
            def save(self, item, value):
                self.events.append('save')
                return False
        backend = Rejected()
        row = load().run_case(backend, dict(id='demo'), 'Second')
        self.assertEqual(row['persistence'], 'failed')
        self.assertEqual(row['failed_phase'], 'save')
        self.assertEqual(backend.events, ['read', 'save'])
        self.assertNotIn('readback', row['observation'])


if __name__ == '__main__':
    unittest.main()
