"""GUI startup journal projection: fixed categories, never paths or raw errors."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    'gui_launch_report', ROOT / 'tools/probe/collect_electronic_detail.py')
REPORT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(REPORT)


class GuiLaunchReport(unittest.TestCase):
    def test_abbrev_value_detail_is_allowlisted_and_optional(self):
        prefix = 'ATOK detail component=aux_failure event=failed reason=abbrev_value'
        for detail in ['fieldcount', 'flag', 'type', 'basename_empty', 'control',
                       'label_length', 'combined_length', 'basename_length',
                       'materialize', 'internal']:
            expected = prefix + ' detail=' + detail
            self.assertEqual(REPORT.sanitize_journal(
                'worker: ' + expected + ' value=SECRET path=/SECRET'), [expected])
        for suffix in ['detail=SECRET', 'detail=flag detail=type',
                       'detail=fieldcountX', 'detail=/SECRET']:
            self.assertEqual(REPORT.sanitize_journal(prefix + ' ' + suffix), [])
        self.assertEqual(REPORT.sanitize_journal(
            'ATOK detail component=aux_failure event=failed reason=host_get detail=flag'), [])
        for fields in [1, 2, 3, 5]:
            expected = prefix + f' detail=fieldcount fields={fields}'
            self.assertEqual(REPORT.sanitize_journal(expected + ' value=SECRET'), [expected])
        for suffix in ['detail=fieldcount fields=0', 'detail=fieldcount fields=4', 'detail=fieldcount fields=6',
                       'detail=fieldcount fields=3 fields=5', 'detail=flag fields=3',
                       'fields=3']:
            self.assertEqual(REPORT.sanitize_journal(prefix + ' ' + suffix), [])

    def test_fixed_aux_failure_reasons_without_private_payload(self):
        reasons = ['allocation', 'readonly_begin', 'host_get', 'reply_shape',
                   'reply_text', 'dicset_reply', 'bitmask_reply', 'edict_reply',
                   'abbrev_reply', 'abbrev_profile', 'abbrev_value', 'encode',
                   'readonly_end']
        for reason in reasons:
            canonical = f'ATOK detail component=aux_failure event=failed reason={reason}'
            self.assertEqual(REPORT.sanitize_journal(
                'worker[123]: ' + canonical + ' path=/SECRET value=SECRET'), [canonical])
        for suffix in ['reason=SECRET', 'reason=abbrev_value reason=host_get',
                       'reason=abbrev_valueX', 'reason=/SECRET']:
            self.assertEqual(REPORT.sanitize_journal(
                'ATOK detail component=aux_failure event=failed ' + suffix), [])
        for raw in [
            'ATOK detail component=aux_failureX event=failed reason=host_get',
            'ATOK detail component=aux_failure event=failedX reason=host_get',
            'ATOK detail component=aux_failure event=failed event=failed reason=host_get',
            'ATOK detail component=aux_failure reason=host_get',
        ]:
            self.assertEqual(REPORT.sanitize_journal(raw), [])

    def projected(self, event, reason, tool='unknown', status=None):
        result = f'ATOK detail component=gui_launch event={event} reason={reason} tool={tool}'
        if status is not None:
            result += f' status={status}'
        return result

    def test_launcher_refusals_are_classified_without_retaining_private_text(self):
        samples = {
            'XAUTHORITY must be an absolute path': 'xauthority',
            'XAUTHORITY must be a readable private file owned by this user': 'xauthority',
            'XAUTHORITY is unavailable: /home/SECRET/.Xauthority': 'xauthority',
            'DISPLAY must be a local X display such as :0 or :1.0': 'display',
            'AUX endpoint is unavailable: /run/user/SECRET/aux.sock': 'endpoint',
            'AUX endpoint peer pid 100 != --owner-pid 200': 'endpoint',
            'socket parent must be privately owned (0700): /SECRET': 'endpoint',
            '--owner-pid 200 is not a live process': 'owner',
            'private GUI home must be private (0700): /SECRET': 'private_home',
            'another ATOK settings GUI is already active: pid=200 tool=SECRET': 'lock_active',
            'settings lock is not a private same-UID file': 'lock_permissions',
            'missing installed GUI layout /SECRET: denied': 'layout',
            'bridge launcher is unavailable: /SECRET': 'installation',
            'PropertyAux product GUI must be executable: /SECRET': 'installation',
            'unrecognised failure /SECRET': 'other',
        }
        for error, reason in samples.items():
            with self.subTest(error=error):
                raw = 'Oct 25 host python3[100]: atokx3-tool.py: ' + error
                self.assertEqual(REPORT.sanitize_journal(raw),
                                 [self.projected('refused', reason)])

    def test_missing_dependencies_and_product_x_errors_are_not_gui_success(self):
        for name, tool in [('PropertyAux', 'propertyaux'), ('DicUTAux', 'dicut')]:
            raw = f'installed {name} prerequisites are missing:\n  - /SECRET/lib.so'
            self.assertEqual(REPORT.sanitize_journal(raw),
                             [self.projected('refused', 'dependencies', tool)])
            raw = f'({name}:123): Gtk-WARNING **: cannot open display: SECRET:0'
            self.assertEqual(REPORT.sanitize_journal(raw),
                             [self.projected('x_error', 'cannot_open_display', tool)])

    def test_bridge_context_status_is_bounded_and_contains_no_protocol_payload(self):
        for api in ['create_context', 'create_context_connect',
                    'create_context_worker_create', 'create_context_alias']:
            raw = f'PAUX_BRIDGE event=api api={api} status=1001 text=SECRET path=/SECRET'
            self.assertEqual(REPORT.sanitize_journal(raw),
                             [self.projected('bridge_api', api, status=1001)])
        for raw in [
            'PAUX_BRIDGE event=api api=SECRET status=1001',
            'PAUX_BRIDGE event=api api=create_context status=-1',
            'PAUX_BRIDGE event=api api=create_context status=65536',
            'PAUX_BRIDGE event=api api=create_context status=1001 status=0',
            'PAUX_BRIDGE event=request ints=SECRET text=SECRET',
            'Traceback SECRET',
            'unrelated program: cannot open display: SECRET',
        ]:
            self.assertEqual(REPORT.sanitize_journal(raw), [])

    def test_actual_early_bridge_api_lines_show_entry_without_claiming_window_success(self):
        # Captured by the disassembler before the context handshake attempt.
        for api in ['initialize', 'create_handle']:
            raw = f'PAUX_BRIDGE event=api api={api} status=0'
            self.assertEqual(REPORT.sanitize_journal(raw),
                             [self.projected('bridge_api', api, status=0)])

    def test_exact_signatures_do_not_accept_lookalike_program_or_event(self):
        for raw in [
            'atokx-tool.py: XAUTHORITY must be an absolute path',
            'not-atokx3-tool.py: DISPLAY must be a local X display such as :0',
            'PAUX_BRIDGE event=api_extra api=create_context status=0',
            'ATOK detail component=gui_launch_extra event=refused reason=other tool=unknown',
        ]:
            self.assertEqual(REPORT.sanitize_journal(raw), [])

    def test_real_root_refusal_has_no_colon_after_program_name(self):
        self.assertEqual(REPORT.sanitize_journal('atokx3-tool.py refuses to run as root'),
                         [self.projected('refused', 'root')])

    def test_lock_failure_classes_do_not_leak_holder_or_path(self):
        samples = {
            'another ATOK settings GUI is already active (the holder did not record its identity)': 'lock_active',
            'cannot open settings lock: [Errno 13] Permission denied: /SECRET': 'lock_open',
            'settings lock is hardlinked to another private file; refusing to write holder metadata into it': 'lock_hardlink',
            'settings lock is not a private same-UID file': 'lock_permissions',
            'settings lock has an unknown error /SECRET': 'lock',
        }
        for error, reason in samples.items():
            expected = self.projected('refused', reason)
            self.assertEqual(REPORT.sanitize_journal('atokx3-tool.py: ' + error), [expected])
            self.assertEqual(REPORT.sanitize_journal(expected), [expected])
        # Previously saved, deliberately coarse reports remain readable.
        old = self.projected('refused', 'lock')
        self.assertEqual(REPORT.sanitize_journal(old), [old])

    def test_projection_roundtrips_through_private_report_and_rejects_bad_enums(self):
        clean = self.projected('refused', 'xauthority')
        self.assertEqual(REPORT.sanitize_journal(clean), [clean])
        with tempfile.TemporaryDirectory() as tmp:
            output = REPORT.write_report(tmp, [clean], 'f0cda5b')
            saved = (Path(output) / 'diagnostics.log').read_text()
            self.assertEqual(saved.strip(), clean)
        for bad in [clean.replace('tool=unknown', 'tool=SECRET'),
                    clean.replace('reason=xauthority', 'reason=SECRET'),
                    clean.replace('event=refused', 'event=SECRET'),
                    clean + ' tool=dicut',
                    'ATOK detail component=gui_launch event=refused reason=xauthority']:
            self.assertEqual(REPORT.sanitize_journal(bad), [])


if __name__ == '__main__':
    unittest.main()
