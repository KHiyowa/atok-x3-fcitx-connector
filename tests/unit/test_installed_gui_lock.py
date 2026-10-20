"""The installed-GUI lock must name a real holder and never invent one.

A refused launch is only ever refused because the kernel refused the ``flock``;
the mere existence (or content) of the lock file is not evidence of a live
holder.  When a real holder is detected, the bounded identity it recorded in
the private lock file may be reported so the refusal is not misleading.
"""
import importlib.util
import pathlib
import os
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
LAUNCHER = ROOT / 'tools/package/installed_gui.py'


def load_launcher():
    spec = importlib.util.spec_from_file_location('installed_gui_under_test', LAUNCHER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class LaunchLockMetadata(unittest.TestCase):
    def setUp(self):
        self.module = load_launcher()
        temporary = tempfile.TemporaryDirectory(prefix='gui-lock-')
        self.addCleanup(temporary.cleanup)
        self.directory = pathlib.Path(temporary.name)
        self.directory.chmod(0o700)

    def lock(self):
        return self.directory / self.module.LOCK_NAME

    def test_holder_records_identity_and_refusal_names_it(self):
        identity = {'pid': 4242, 'tool': 'DicUTAux', 'owner_pid': 99,
                    'started': '2026-10-19T10:00:00+0900'}
        with self.module.LaunchLock(self.directory, identity):
            recorded = self.lock().read_text(encoding='utf-8')
            self.assertIn('pid=4242', recorded)
            self.assertIn('tool=DicUTAux', recorded)
            self.assertIn('owner_pid=99', recorded)
            with self.assertRaises(self.module.LauncherError) as caught:
                with self.module.LaunchLock(self.directory,
                                            {'pid': 1, 'tool': 'PropertyAux'}):
                    pass
        message = str(caught.exception)
        self.assertIn('another ATOK settings GUI is already active', message)
        # The refusal names the tool and process that actually holds the lock.
        self.assertIn('DicUTAux', message)
        self.assertIn('4242', message)

    def test_unrecorded_live_holder_is_refused_without_invented_identity(self):
        with self.module.LaunchLock(self.directory, {}):
            self.assertEqual(self.lock().read_text(encoding='utf-8'), '')
            with self.assertRaises(self.module.LauncherError) as caught:
                with self.module.LaunchLock(self.directory, {'pid': 7}):
                    pass
        message = str(caught.exception)
        self.assertIn('another ATOK settings GUI is already active', message)
        self.assertIn('did not record its identity', message)
        self.assertNotIn('tool=', message)

    def test_empty_stale_lock_file_is_not_a_holder(self):
        self.lock().write_text('', encoding='utf-8')
        self.lock().chmod(0o600)
        with self.module.LaunchLock(self.directory, {'pid': 11, 'tool': 'PropertyAux'}):
            pass

    def test_hardlinked_lock_never_truncates_an_unrelated_private_file(self):
        unrelated = self.directory / 'unrelated-user-file'
        unrelated.write_text('must remain unchanged', encoding='utf-8')
        unrelated.chmod(0o600)
        os.link(unrelated, self.lock())
        with self.assertRaises(self.module.LauncherError):
            with self.module.LaunchLock(self.directory, {'pid': 11, 'tool': 'DicUTAux'}):
                pass
        self.assertEqual(unrelated.read_text(encoding='utf-8'), 'must remain unchanged')

    def test_stale_content_without_a_live_holder_is_overwritten(self):
        self.lock().write_text('pid=1 tool=DicUTAux\n', encoding='utf-8')
        self.lock().chmod(0o600)
        with self.module.LaunchLock(self.directory, {'pid': 23, 'tool': 'PropertyAux'}):
            recorded = self.lock().read_text(encoding='utf-8')
        self.assertIn('pid=23', recorded)
        self.assertIn('tool=PropertyAux', recorded)
        self.assertNotIn('DicUTAux', recorded)

    def test_recorded_identity_is_bounded_to_one_printable_line(self):
        identity = {'pid': 5, 'tool': 'DicUTAux\npid=1 tool=Injected',
                    'owner_pid': 2, 'started': 'x' * 4096}
        with self.module.LaunchLock(self.directory, identity):
            recorded = self.lock().read_bytes()
        self.assertLessEqual(len(recorded), 1024)
        self.assertEqual(recorded.count(b'\n'), 1)
        self.assertTrue(recorded.endswith(b'\n'))
        self.assertNotIn(b'\r', recorded)
        # Exactly the four real fields; a value can never forge another field.
        self.assertEqual(recorded.count(b'='), 4)
        self.assertNotIn(b'pid=1 ', recorded)


if __name__ == '__main__':
    unittest.main()
