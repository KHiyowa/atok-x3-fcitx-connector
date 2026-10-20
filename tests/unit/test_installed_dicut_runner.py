"""Installed DicUT runner: summary contract, frame analysis and drift guards."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


def load(name, relative):
    spec = importlib.util.spec_from_file_location(name, ROOT / relative)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


runner = load('run_installed_dicut', 'tools/probe/run_installed_dicut.py')

# The exact contract enforced by tests/probe/check_installed_dicut.py.
CHECKER_TRUE = (
    'isolated_install_completed', 'real_gui', 'real_le', 'real_fcitx_engine',
    'network_none', 'product_readonly', 'fresh_private_store',
    'installed_launcher_used', 'menu_action_triggered',
    'gui_input_commit_matches_entry', 'normal_input_after_gui',
    'original_client_input_after_gui',
    'registration_ack_observed', 'real_le_list_entry_matches',
    'conversion_matches_registered_word', 'dictionary_survives_worker_restart',
    'real_le_list_after_restart_matches', 'worker_pid_changed_on_restart',
    'fcitx_alive_after_gui_close', 'uninstall_completed',
    'private_store_preserved_on_uninstall', 'input_after_context_recreate',
)
CHECKER_FALSE = ('host_display_used', 'host_home_used',
                 'runtime_source_repo_visible', 'legacy_fresh_attestation_reused')
CHECKER_SCALARS = ('worker_gui_role', 'registration_source', 'gui_input_source',
                   'commit_source', 'gui_exit_status', 'worker_exit_status',
                   'idle_seconds_after_context_destroy')


class InstalledDicutRunnerContract(unittest.TestCase):
    def test_summary_template_covers_the_whole_checker_contract(self):
        summary = runner.summary_template('/tmp/opencode/evidence')
        for key in CHECKER_TRUE + CHECKER_FALSE + CHECKER_SCALARS:
            self.assertIn(key, summary)
        # No positive observation may start as a pass, and no negative one may
        # start as a proven False, so a bootstrap run can never slip through.
        for key in CHECKER_TRUE:
            self.assertIsNot(summary[key], True)
        for key in CHECKER_FALSE:
            self.assertIsNot(summary[key], False)
        for key in CHECKER_SCALARS:
            self.assertIsNone(summary[key])

    def test_required_key_sets_match_the_checker(self):
        self.assertEqual(tuple(runner.CHECKER_BOOL_TRUE), CHECKER_TRUE)
        # The checker's own guard list must stay covered by the runner.
        spec = importlib.util.spec_from_file_location(
            'check_installed_dicut', ROOT / 'tests/probe/check_installed_dicut.py')
        checker = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(checker)
        source = (ROOT / 'tests/probe/check_installed_dicut.py').read_text()
        for key in CHECKER_TRUE + CHECKER_FALSE + CHECKER_SCALARS:
            self.assertIn(f"'{key}'", source)
        self.assertTrue(callable(checker.validate))

    def test_no_acceptance_boolean_is_written_from_a_constant(self):
        source = (ROOT / 'tools/probe/run_installed_dicut.py').read_text()
        # Every positive observation assignment must read an observation, not a
        # literal True.
        for key in CHECKER_TRUE:
            for line in source.splitlines():
                if line.strip().startswith(f"summary['{key}'] =") and '= True' in line:
                    self.fail(f'{key} is forced to True by a constant: {line.strip()}')


class InstalledDicutFrameAnalysis(unittest.TestCase):
    def frame(self, direction, kind, request, session, **extra):
        return dict(direction=direction, type=kind, request=request, session=session, **extra)

    def test_explicit_type16_create_and_done_is_the_native_dicut_role(self):
        events = [self.frame('client_to_worker', runner.WIRE_CREATE, 1, 1),
                  self.frame('client_to_worker', runner.WIRE_CREATE_NATIVE_DICUT, 2, 2),
                  self.frame('worker_to_client', runner.WIRE_DONE, 2, 2)]
        result = runner.analyze_frames(events)
        self.assertEqual(result['worker_gui_role'], 'native_dicut')
        self.assertFalse(result['legacy_fresh_attestation_reused'])

    def test_legacy_fresh_dicut_role_is_flagged(self):
        events = [self.frame('client_to_worker', runner.WIRE_CREATE_DICUT, 1, 1),
                  self.frame('worker_to_client', runner.WIRE_DONE, 1, 1)]
        result = runner.analyze_frames(events)
        self.assertIsNone(result['worker_gui_role'])
        self.assertTrue(result['legacy_fresh_attestation_reused'])

    def test_uncompleted_type16_create_is_not_a_role(self):
        events = [self.frame('client_to_worker', runner.WIRE_CREATE_NATIVE_DICUT, 2, 2)]
        result = runner.analyze_frames(events)
        self.assertIsNone(result['worker_gui_role'])

    def test_commits_and_aux_commands_are_collected(self):
        events = [
            self.frame('worker_to_client', runner.WIRE_COMMIT, 3, 1, text='京橋ひよわ'),
            dict(direction='client_to_worker', type=runner.WIRE_DICUT_INITIAL, request=4, session=2,
                 aux={'ints': [5, 0, 0x0520002c, 0, 0], 'strings': []}),
        ]
        result = runner.analyze_frames(events)
        self.assertEqual(result['commits'], ['京橋ひよわ'])
        self.assertIn(0x0520002c, result['aux_request_commands'])

    def test_normal_session_ready_requires_completed_create_and_focus(self):
        completed = [self.frame('worker_to_client', runner.WIRE_DONE, 9, 1)]
        self.assertTrue(runner.normal_session_ready(
            completed + [self.frame('client_to_worker', runner.WIRE_CREATE, 9, 1),
                         self.frame('client_to_worker', runner.WIRE_FOCUS, 9, 1)]))
        self.assertFalse(runner.normal_session_ready(
            [self.frame('client_to_worker', runner.WIRE_CREATE, 9, 1),
             self.frame('client_to_worker', runner.WIRE_FOCUS, 9, 1)]))


class InstalledDicutHelpers(unittest.TestCase):
    def test_proxy_wrapper_isolates_each_worker_generation(self):
        script = runner.proxy_wrapper_script('/usr/lib/x86_64-linux-gnu/atokx3/atok-worker')
        self.assertIn('worker-generation', script)
        self.assertIn('worker-frames-$n.json', script)
        self.assertIn('/probe/native_worker_proxy.py', script)
        # The proxy's upstream socket is derived from the Engine-provided
        # per-generation socket argv, never a fixed runtime-root path: that path
        # is what the native supervisor owns and cleans up per generation.
        self.assertIn('dirname "$2"', script)
        self.assertNotIn('/run/atok/atokx3/worker-real', script)
        # The Engine argv (including --native-store/--native-gui/--native-dicut)
        # is forwarded untouched to the real worker.
        self.assertIn('-- "$@"', script)

    def test_dicut_menu_probe_activates_the_product_action(self):
        source = (ROOT / 'tests/probe/fcitx_dicut_menu_probe.cpp').read_text()
        self.assertIn('atokx3-dicut', source)
        self.assertIn('lookupAction', source)
        self.assertIn('activate', source)

    def test_bootstrap_keeps_distro_addon_discovery_and_dicut_capture(self):
        script = runner.bootstrap_script()
        self.assertNotIn('FCITX_ADDON_DIRS', script)
        self.assertIn('fcitx5 --replace', script)
        self.assertIn('ATOK_DICUT_CAPTURE_PAYLOAD=1', script)

    def test_bootstrap_restarts_fcitx_controllably_per_generation(self):
        script = runner.bootstrap_script()
        # A controlled shutdown + relaunch of a whole session bus, not a worker
        # SIGTERM, and one log per generation.
        self.assertIn('restart-fcitx', script)
        self.assertIn('fcitx-generation', script)
        self.assertIn('fcitx-\'"$fcitx_session"\'.log', script)
        self.assertIn('dbus-run-session', script)
        self.assertIn('fcitx5-remote -e', script)

    def test_normal_input_after_gui_requires_a_real_committed_key(self):
        events = [
            dict(direction='client_to_worker', type=runner.WIRE_CREATE, request=1, session=1),
            dict(direction='client_to_worker', type=runner.WIRE_CREATE_NATIVE_DICUT, request=2, session=2),
            dict(direction='worker_to_client', type=runner.WIRE_DONE, request=2, session=2),
        ]
        gui_index = 1
        self.assertFalse(runner.normal_input_after_gui(events, 1, gui_index))
        events += [dict(direction='client_to_worker', type=runner.WIRE_KEY, request=3, session=1)]
        self.assertFalse(runner.normal_input_after_gui(events, 1, gui_index))
        events += [dict(direction='worker_to_client', type=runner.WIRE_COMMIT, request=3, session=1,
                        text='あ')]
        self.assertTrue(runner.normal_input_after_gui(events, 1, gui_index))

    def test_original_client_input_requires_same_live_client_and_real_mirror(self):
        events = [
            dict(direction='client_to_worker', type=runner.WIRE_CREATE, request=1, session=1),
            dict(direction='client_to_worker', type=runner.WIRE_CREATE_NATIVE_DICUT,
                 request=2, session=2),
            dict(direction='worker_to_client', type=runner.WIRE_DONE, request=2, session=2),
            dict(direction='client_to_worker', type=runner.WIRE_KEY, request=3, session=1),
            dict(direction='worker_to_client', type=runner.WIRE_COMMIT, request=3,
                 session=1, text='登録語'),
        ]
        self.assertTrue(runner.original_client_input_after_gui(
            events, 1, 1, window_reused=True, pid_reused=True, alive=True,
            no_restart=True, mirror='登録語', expected='登録語'))
        for evidence in ({'window_reused': False}, {'pid_reused': False},
                         {'alive': False}, {'no_restart': False},
                         {'mirror': '別の文字列'}):
            args = dict(window_reused=True, pid_reused=True, alive=True,
                        no_restart=True, mirror='登録語', expected='登録語')
            args.update(evidence)
            self.assertFalse(runner.original_client_input_after_gui(events, 1, 1, **args))

    def test_conversion_phase_does_not_close_or_relaunch_the_original_client(self):
        import ast
        tree = ast.parse((ROOT / 'tools/probe/run_installed_dicut.py').read_text())
        conversion = next(node for node in tree.body
                          if isinstance(node, ast.FunctionDef) and node.name == '_conversion_phase')
        calls = {node.func.id for node in ast.walk(conversion)
                 if isinstance(node, ast.Call) and isinstance(node.func, ast.Name)}
        self.assertNotIn('_launch_entry', calls)
        source = (ROOT / 'tools/probe/run_installed_dicut.py').read_text()
        body = ast.get_source_segment(source, conversion)
        self.assertNotIn('windowclose', body)

    def test_listing_decoder_reuses_the_shared_frame_parser(self):
        target = {'word': '京橋ひよわ', 'reading': 'きょうばしひよわ'}
        text = ('DICUT_CAPTURE event=aux_reply command=0x05200001 ni=12 ns=2 '
                'ints=12,2,3,256,1,1,0,1,1,4,2,0 '
                f'str0_utf16be={target["reading"].encode("utf-16-be").hex()} '
                f'str1_utf16be={target["word"].encode("utf-16-be").hex()}')

        with tempfile.TemporaryDirectory(prefix='listing-decode-') as directory:
            path = Path(directory) / 'capture.log'
            path.write_text(text + '\n', encoding='utf-8')
            self.assertTrue(runner.decode_listing_evidence(path, target))
            path.write_text(text.replace(target['word'].encode('utf-16-be').hex(),
                                         '別名'.encode('utf-16-be').hex()) + '\n', encoding='utf-8')
            self.assertFalse(runner.decode_listing_evidence(path, target))

    def test_launcher_wrapper_records_real_exit_status(self):
        source = (ROOT / 'tests/probe/dicut_gui_launcher.py').read_text()
        self.assertIn('ATOK_INSTALLED_DICUT_LAUNCHER', source)
        self.assertIn('returncode', source)
        self.assertIn('forwarded_argv', source)
        # It only records; it never fabricates a success code.
        self.assertNotIn('returncode"] = 0', source)

    def test_gtk_observer_is_a_passive_gtk_module(self):
        source = (ROOT / 'tests/probe/dicut_gtk_observer.c').read_text()
        self.assertIn('gtk_module_init', source)
        self.assertIn('g_timeout_add', source)
        self.assertIn('gtk_window_get_focus', source)
        # Never changes focus or contents.
        self.assertNotIn('gtk_entry_set_text', source)
        self.assertNotIn('gtk_widget_grab_focus', source)

    def test_parse_clicks_validates_overrides(self):
        defaults = runner.parse_clicks(None)
        self.assertEqual(defaults['word'], list(runner.DEFAULT_DICUT_CLICKS['word']))
        overridden = runner.parse_clicks('{"word": [1, 2]}')
        self.assertEqual(overridden['word'], [1, 2])
        with self.assertRaises(SystemExit):
            runner.parse_clicks('{"nope": [1, 2]}')
        with self.assertRaises(SystemExit):
            runner.parse_clicks('not json')


if __name__ == '__main__':
    unittest.main()
