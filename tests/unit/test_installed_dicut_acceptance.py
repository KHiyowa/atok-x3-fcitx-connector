"""A partial/bootstrap dictionary run must never pass the full acceptance."""
import importlib.util
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('installed_dicut_acceptance', ROOT / 'tests/probe/check_installed_dicut.py')
acceptance = importlib.util.module_from_spec(spec)
spec.loader.exec_module(acceptance)


class InstalledDicUTAcceptance(unittest.TestCase):
    def complete(self):
        result = dict.fromkeys((
            'isolated_install_completed', 'real_gui', 'real_le', 'real_fcitx_engine',
            'network_none', 'product_readonly', 'fresh_private_store',
            'installed_launcher_used', 'menu_action_triggered',
            'gui_input_commit_matches_entry', 'normal_input_after_gui',
            'original_client_input_after_gui',
            'registration_ack_observed', 'real_le_list_entry_matches',
            'conversion_matches_registered_word', 'dictionary_survives_worker_restart',
            'real_le_list_after_restart_matches', 'worker_pid_changed_on_restart',
            'fcitx_alive_after_gui_close', 'uninstall_completed',
            'private_store_preserved_on_uninstall', 'input_after_context_recreate'), True)
        result.update(dict.fromkeys(('host_display_used', 'host_home_used',
                                    'runtime_source_repo_visible',
                                    'legacy_fresh_attestation_reused'), False))
        result.update(worker_gui_role='native_dicut', registration_source='genuine_DicUTAux',
                      gui_input_source='XTest_key_events', commit_source='LE_IMM_COMMIT',
                      gui_exit_status=1, worker_exit_status=0,
                      idle_seconds_after_context_destroy=12)
        return result

    def test_requires_every_observation(self):
        good = self.complete()
        acceptance.validate(good)
        for key, value in good.items():
            with self.subTest(key=key):
                missing = dict(good)
                del missing[key]
                with self.assertRaises((AssertionError, KeyError)):
                    acceptance.validate(missing)
                if type(value) is bool:
                    wrong = dict(good, **{key: not value})
                    with self.assertRaises(AssertionError):
                        acceptance.validate(wrong)

    def test_rejects_killed_gui_and_short_idle(self):
        for key, value in (('gui_exit_status', 143), ('worker_exit_status', 10),
                           ('idle_seconds_after_context_destroy', 10),
                           ('worker_gui_role', 'fresh_dicut'),
                           ('registration_source', 'synthetic_payload')):
            with self.subTest(key=key), self.assertRaises(AssertionError):
                acceptance.validate(dict(self.complete(), **{key: value}))


if __name__ == '__main__':
    unittest.main()
