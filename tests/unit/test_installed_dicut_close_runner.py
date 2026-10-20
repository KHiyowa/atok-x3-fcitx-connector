"""Titlebar-close / post-close settings acceptance must use genuine evidence.

The close checker (``tests/probe/check_installed_dicut_close.py``) requires a
real window-manager titlebar close, a genuinely free shared GUI lock, and real
input from both the original and a distinct second ordinary client.  These
source/AST guards keep the runner honest: they never let a synthetic
XDestroyWindow, a window disappearance, a mere lock-file existence, or a
constant be promoted to a pass.
"""
import ast
import importlib.util
import os
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
RUNNER = ROOT / 'tools/probe/run_installed_dicut.py'
CLOSE_CHECKER = ROOT / 'tests/probe/check_installed_dicut_close.py'
sys.path.insert(0, str(ROOT / 'tests/probe'))


def _module(name, relative):
    spec = importlib.util.spec_from_file_location(name, ROOT / relative)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


runner = _module('run_installed_dicut', 'tools/probe/run_installed_dicut.py')


def _function(name):
    tree = ast.parse(RUNNER.read_text())
    node = next(item for item in tree.body
                if isinstance(item, ast.FunctionDef) and item.name == name)
    return ast.get_source_segment(RUNNER.read_text(), node)


class CloseRunnerContract(unittest.TestCase):
    def test_scratch_root_is_configurable_when_tmpfs_is_full(self):
        self.assertIn('--scratch-root', RUNNER.read_text())
        self.assertIn('--scratch-root', CLOSE_CHECKER.read_text())
        self.assertIn('args.scratch_root', _function('main'))

    def test_scratch_root_must_stay_below_tmp_opencode(self):
        base = Path('/tmp/opencode')
        base.mkdir(parents=True, exist_ok=True)
        # A scratch root outside the installer's boundary must be rejected up
        # front (never accepted and then failed during install).
        for outside in ('/var/tmp/atok-x3-vm-close-scratch-20261019-01',
                        '/var/tmp/anything-else', str(Path(tempfile.gettempdir())),
                        str(ROOT.parent)):
            with self.subTest(outside=outside), self.assertRaises(SystemExit):
                runner.validated_scratch_root(outside)
        # The default root and a private child of it are the only supported
        # values; the child is created 0700, owner-only.
        child = base / f'unit-scratch-{os.getpid()}'
        try:
            self.assertEqual(runner.validated_scratch_root(str(base)), base)
            self.assertEqual(runner.validated_scratch_root(str(child)), child)
            self.assertTrue(child.is_dir())
            self.assertEqual(child.stat().st_uid, os.getuid())
            self.assertEqual(child.stat().st_mode & 0o077, 0)
        finally:
            if child.is_dir():
                child.rmdir()
        # The symlink guard is not loosened: a symlink below the boundary is
        # still rejected even though it resolves inside it.
        target = base / f'unit-scratch-target-{os.getpid()}'
        link = base / f'unit-scratch-link-{os.getpid()}'
        try:
            target.mkdir(mode=0o700, exist_ok=True)
            if not link.is_symlink():
                link.symlink_to(target)
            with self.assertRaises(SystemExit):
                runner.validated_scratch_root(str(link))
        finally:
            if link.is_symlink():
                link.unlink()
            if target.is_dir():
                target.rmdir()

    def test_summary_template_starts_every_close_field_unknown(self):
        summary = runner.summary_template('/tmp/opencode/evidence')
        for key in (tuple(runner.CLOSE_CHECKER_BOOL_TRUE)
                    + tuple(runner.CLOSE_CHECKER_BOOL_FALSE)
                    + tuple(runner.CLOSE_CHECKER_SCALARS)):
            self.assertIn(key, summary)
            self.assertIsNone(summary[key], key)

    def test_titlebar_close_maps_to_the_acceptance_value(self):
        self.assertEqual(runner.CLOSE_METHODS['titlebar'], 'wm_titlebar_button')
        self.assertIn('windowclose', runner.CLOSE_METHODS)

    def test_close_and_confirm_branches_on_the_titlebar_method(self):
        body = _function('_close_and_confirm')
        self.assertIn('wm_titlebar_button', body)
        self.assertIn('_click_titlebar_close', body)
        self.assertIn('windowclose', body)

    def test_titlebar_close_is_a_real_pointer_click_not_a_synthetic_destroy(self):
        body = _function('_click_titlebar_close')
        # Real XTest pointer motion + press at the WM-reported decoration point.
        self.assertIn('mousemove', body)
        self.assertIn('click', body)
        self.assertIn('_NET_FRAME_EXTENTS', body)
        # Never substitute a synthetic client/destroy or a WM close request.
        for forbidden in ('windowclose', 'windowkill', 'xdotool key alt+F4', 'wmctrl'):
            self.assertNotIn(forbidden, body)

    def test_close_is_never_confirmed_from_window_disappearance_alone(self):
        # The lingering product process must gate the result, not the map state.
        body = _function('_close_and_confirm')
        self.assertIn('_product_gui_processes', body)
        self.assertIn('gui_product_lingering_after_close', body)

    def test_shared_lock_is_probed_by_a_real_flock_not_file_existence(self):
        ensure = _function('_ensure_lock_probe')
        self.assertIn('gui-lock-probe.py', ensure)
        probe = runner.GUI_LOCK_PROBE
        self.assertIn('LOCK_EX', probe)
        self.assertIn('LOCK_NB', probe)
        self.assertIn('flock', probe)
        self.assertIn('_ensure_lock_probe', _function('_gui_lock_free'))

    def test_settings_phase_uses_the_registered_action_and_two_clients(self):
        body = _function('_verify_settings_after_close')
        for token in ('menu-trigger', 'propertyaux_after_dicut_started',
                      'propertyaux_after_dicut_closed', 'propertyaux_exit_status',
                      'original_client_after_settings', 'second_client_after_settings',
                      '_launch_second_entry'):
            self.assertIn(token, body)

    def test_finalize_only_enforces_close_fields_in_verify_mode(self):
        body = _function('_finalize')
        self.assertIn("verify_settings_after_close", body)
        self.assertIn('CLOSE_CHECKER_BOOL_TRUE', body)
        self.assertIn('CLOSE_CHECKER_BOOL_FALSE', body)

    def test_verified_close_does_not_accept_the_legacy_destroy_path(self):
        body = _function('_finalize')
        # Adding a second real control must not broaden strict verification to
        # every diagnostic method (notably xdotool's legacy windowclose).
        self.assertNotIn('CLOSE_METHODS.values()', body)
        self.assertIn('wm_titlebar_button', body)
        self.assertIn('dicuit_exit_button', body)

    def test_exit_control_is_a_real_click_and_records_the_actual_target(self):
        from unittest.mock import patch
        window = {'window': '42', 'x': 100, 'y': 200, 'width': 632, 'height': 592}
        with patch.object(runner, '_screenshot'), \
                patch.object(runner, '_find_titled_window', side_effect=[window, None]), \
                patch.object(runner, 'docker_exec') as execute, \
                patch.object(runner.time, 'sleep'):
            attempts, relative = runner._click_exit_button(
                'fixture-container', {}, Path('/tmp/opencode/evidence'), window,
                {'exit_button': [520, 577]})
        self.assertEqual(relative, [520, 577])
        self.assertEqual(attempts[0]['point'], [620, 777])
        self.assertEqual(attempts[0]['window'], '42')
        self.assertEqual(execute.call_args.args[1],
                         ['xdotool', 'mousemove', '--sync', '620', '777', 'click', '1'])
        self.assertEqual(runner.CLOSE_METHODS['exit-button'], 'dicuit_exit_button')

    def test_settings_gui_is_closed_by_the_real_wm_button_not_a_destroy(self):
        body = _function('_verify_settings_after_close')
        # The settings window must be finished the same way the user finishes it.
        self.assertIn('_click_titlebar_close', body)
        self.assertIn('PROPERTYAUX_WINDOW_TITLE', body)
        # The old synthetic destroy of the *settings* toplevel is gone; the
        # remaining windowclose only destroys the runner's own throwaway test
        # client, which is not a product GUI.
        self.assertNotIn("'windowclose', window['window']", body)
        # A hide-without-exit must be preserved, not reported as a clean exit.
        self.assertIn('propertyaux_lingering_after_close', body)
        self.assertIn('propertyaux_exit_status', body)

    def test_second_client_has_a_distinct_title_and_position(self):
        source = (ROOT / 'tools/probe/native_xim_entry.c').read_text()
        # The client accepts an optional title and position so the runner can
        # open a distinct second application window without overlap.
        self.assertIn('usage: %s OUTPUT_JSON [TITLE [X Y]]', source)
        self.assertIn('atoi(argv[3])', source)
        self.assertIn('atoi(argv[4])', source)
        self.assertIn('gtk_window_set_title(GTK_WINDOW(window), title)', source)

    def test_post_restart_close_reuses_the_real_titlebar_click(self):
        body = _function('_worker_restart_persistence')
        # The second (post-restart) genuine DicUT toplevel must be finished with
        # the same real WM decoration click, not the legacy client-message close.
        self.assertIn('summary.get(\'close_method\')', body)
        self.assertIn('_click_titlebar_close', body)
        self.assertIn('post_restart_close_method', body)
        self.assertIn('post_restart_titlebar_close_attempts', body)
        self.assertIn('post_restart_titlebar_close_frame_extents', body)
        self.assertIn('post_restart_dicuit_window_after_close', body)


class CloseCheckerContract(unittest.TestCase):
    def setUp(self):
        self.checker = _module('check_installed_dicut_close', 'tests/probe/check_installed_dicut_close.py')
        self.base = _module('check_installed_dicut', 'tests/probe/check_installed_dicut.py')

    def test_checker_uses_the_shared_base_acceptance(self):
        source = CLOSE_CHECKER.read_text()
        self.assertIn('validate_dictionary', source)
        self.assertIn("'wm_titlebar_button'", source)

    def test_checker_rejects_a_lingering_product_and_requires_real_input(self):
        report = {
            'isolated_install_completed': True, 'real_gui': True, 'real_le': True,
            'real_fcitx_engine': True, 'network_none': True, 'product_readonly': True,
            'fresh_private_store': True, 'installed_launcher_used': True,
            'menu_action_triggered': True, 'gui_input_commit_matches_entry': True,
            'normal_input_after_gui': True, 'original_client_input_after_gui': True,
            'registration_ack_observed': True, 'real_le_list_entry_matches': True,
            'conversion_matches_registered_word': True,
            'dictionary_survives_worker_restart': True,
            'real_le_list_after_restart_matches': True, 'worker_pid_changed_on_restart': True,
            'fcitx_alive_after_gui_close': True, 'uninstall_completed': True,
            'private_store_preserved_on_uninstall': True, 'input_after_context_recreate': True,
            'host_display_used': False, 'host_home_used': False,
            'runtime_source_repo_visible': False, 'legacy_fresh_attestation_reused': False,
            'worker_gui_role': 'native_dicut', 'registration_source': 'genuine_DicUTAux',
            'gui_input_source': 'XTest_key_events', 'commit_source': 'LE_IMM_COMMIT',
            'gui_exit_status': 1, 'worker_exit_status': 0,
            'idle_seconds_after_context_destroy': 12,
            'close_method': 'wm_titlebar_button',
            'propertyaux_after_dicut_started': True, 'propertyaux_after_dicut_closed': True,
            'gui_lock_reacquired_after_dicut': True, 'original_client_after_settings': True,
            'second_client_after_settings': True, 'gui_product_lingering_after_close': False,
            'propertyaux_exit_status': 1,
            'propertyaux_lingering_after_close': False,
            'original_client_handoff_back': True,
            'original_client_window_reused': True, 'original_client_pid_reused': True,
            'second_client_window_reused': True, 'second_client_pid_reused': True,
            'original_client_window': '0x2a00007', 'second_client_window': '0x2c00007',
            'original_client_pid': 31001, 'second_client_pid': 31002,
        }
        self.checker.validate(report)
        for key, value in (('gui_product_lingering_after_close', True),
                           ('gui_lock_reacquired_after_dicut', False),
                           ('second_client_after_settings', False),
                           ('close_method', 'xdotool_windowclose'),
                           ('propertyaux_exit_status', 143),
                           ('propertyaux_lingering_after_close', True)):
            with self.subTest(key=key), self.assertRaises((AssertionError, KeyError)):
                self.checker.validate(dict(report, **{key: value}))
        # The original client must be unchanged and reused, the second client
        # genuinely distinct, and the foreground handed back.
        for key, value in (('original_client_handoff_back', False),
                           ('original_client_window_reused', False),
                           ('original_client_pid_reused', False),
                           ('second_client_window_reused', False),
                           ('second_client_pid_reused', False),
                           ('second_client_pid', 31001),
                           ('original_client_pid', 31002),
                           ('second_client_window', '0x2a00007'),
                           ('original_client_window', '0x2c00007')):
            with self.subTest(key=key, value=value), self.assertRaises((AssertionError, KeyError)):
                self.checker.validate(dict(report, **{key: value}))

    def test_product_logs_must_exist_and_be_free_of_gtk_errors(self):
        with tempfile.TemporaryDirectory(prefix='product-logs-') as temporary:
            output = Path(temporary)
            (output / 'private').mkdir()
            clean = output / 'private/gui-product-1.log'
            clean.write_text('normal product startup/shutdown\n', encoding='utf-8')
            self.assertEqual(self.checker.validate_product_logs(output), [clean])
            # A log ending on window destruction (not the product's own exit)
            # carries these GTK/X errors and must never be accepted.
            for marker in ('X Error of failed request:  BadDrawable',
                           'Gtk-CRITICAL **: the widget was unexpectedly destroyed',
                           'invalid unclassed pointer in cast to GtkWidget',
                           'GLib-GObject-CRITICAL **: invalid uninstantiatable type'):
                with self.subTest(marker=marker), self.assertRaises(AssertionError):
                    clean.write_text(f'startup\n{marker}\n', encoding='utf-8')
                    self.checker.validate_product_logs(output)
            clean.write_text('normal product startup/shutdown\n', encoding='utf-8')
            clean.unlink()
            with self.assertRaises(AssertionError):
                self.checker.validate_product_logs(output)
            # A launcher record whose product log was never captured means the
            # phase ended before the product's own cleanup: reject it too, even
            # when some other generation did capture a clean log.
            (output / 'private/gui-product-2.log').write_text('clean\n', encoding='utf-8')
            (output / 'private/gui-launcher-1.json').write_text('{"generation": 1}', encoding='utf-8')
            with self.assertRaises(AssertionError):
                self.checker.validate_product_logs(output)


if __name__ == '__main__':
    unittest.main()
