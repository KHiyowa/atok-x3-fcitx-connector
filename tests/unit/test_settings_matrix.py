"""Synthetic contracts for the isolated settings audit, not product fixtures."""
import importlib.util
import pathlib
import unittest


PATH = pathlib.Path(__file__).resolve().parents[2] / 'tools/probe/settings_matrix.py'


def load():
    spec = importlib.util.spec_from_file_location('settings_matrix', PATH)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def item(identity='demo:0', **changes):
    result = dict(id=identity, section='General', key='Choice', codec=2,
                  enum=[dict(value=0, label='First'), dict(value=1, label='Second')],
                  min=0, max=1, wire_identity_ambiguous=False)
    result.update(changes)
    return result


class SettingsMatrixTest(unittest.TestCase):
    def test_inventory_keeps_unprobeable_items(self):
        rows = load().plan_cases([item(), item('blob:0', key='Blob', codec=4, enum=[])])
        self.assertEqual([r['id'] for r in rows], ['demo:0', 'blob:0'])
        self.assertEqual(rows[0]['candidates'], ['First', 'Second'])
        self.assertEqual(rows[1]['candidates'], [])
        self.assertTrue(rows[1]['skip_reason'])

    def test_aliases_are_not_silently_joined_or_written(self):
        rows = load().plan_cases([item(), item('demo:1')])
        self.assertTrue(all(r['skip_reason'] for r in rows))
        self.assertTrue(all(not r['candidates'] for r in rows))

    def test_missing_enum_does_not_authorize_numeric_or_blob_mutation(self):
        rows = load().plan_cases([item(codec=3, enum=[])])
        self.assertEqual(rows[0]['candidates'], [])
        self.assertTrue(rows[0]['skip_reason'])

    def test_scalar_enum_labels_must_be_distinct(self):
        with self.assertRaises(ValueError):
            load().plan_cases([item(enum=[dict(value=0, label='Same'), dict(value=1, label='Same')])])

    def test_ack_alone_is_not_save_success(self):
        result = load().classify_case(dict(target='Second', baseline='First', save_ack=True))
        self.assertEqual(result['persistence'], 'unverified')
        self.assertEqual(result['effect'], 'unverified')

    def test_unchanged_target_is_not_a_valid_change_test(self):
        result = load().classify_case(dict(target='First', baseline='First', save_ack=True,
                                          readback='First', reopened='First', restarted='First'))
        self.assertEqual(result['persistence'], 'unverified')

    def test_readback_mismatch_identifies_failure_phase(self):
        result = load().classify_case(dict(target='Second', baseline='First', save_ack=True,
                                          readback='First'))
        self.assertEqual(result['persistence'], 'failed')
        self.assertEqual(result['failed_phase'], 'readback')

    def test_reopen_is_not_worker_restart(self):
        result = load().classify_case(dict(target='Second', baseline='First', save_ack=True,
                                          readback='Second', reopened='Second'))
        self.assertEqual(result['persistence'], 'unverified')

    def test_restart_mismatch_is_not_success(self):
        result = load().classify_case(dict(target='Second', baseline='First', save_ack=True,
                                          readback='Second', reopened='Second', restarted='First'))
        self.assertEqual(result['persistence'], 'failed')
        self.assertEqual(result['failed_phase'], 'restart')

    def test_persistence_does_not_prove_gui_or_behavior(self):
        result = load().classify_case(dict(target='Second', baseline='First', save_ack=True,
                                          readback='Second', reopened='Second', restarted='Second'))
        self.assertEqual(result['persistence'], 'passed')
        self.assertEqual(result['effect'], 'unverified')
        self.assertEqual(result['gui'], 'unverified')

    def test_behavior_requires_explicit_observation(self):
        observation = dict(target='Second', baseline='First', save_ack=True,
                           readback='Second', reopened='Second', restarted='Second',
                           behavior_expected='B', behavior_observed='A')
        self.assertEqual(load().classify_case(observation)['effect'], 'failed')

    def test_missing_baseline_or_target_cannot_pass(self):
        observation = dict(save_ack=True, readback='Second', reopened='Second', restarted='Second')
        self.assertEqual(load().classify_case(observation)['persistence'], 'unverified')
        observation['target'] = 'Second'
        self.assertEqual(load().classify_case(observation)['persistence'], 'unverified')

    def test_explicit_save_rejection_is_failure_not_unverified(self):
        result = load().classify_case(dict(target='Second', baseline='First', save_ack=False))
        self.assertEqual(result['persistence'], 'failed')
        self.assertEqual(result['failed_phase'], 'save')


if __name__ == '__main__':
    unittest.main()
