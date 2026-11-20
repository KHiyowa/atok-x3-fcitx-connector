import pathlib
import re
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SOURCE = (ROOT / "src/worker/main.c").read_text()


class SpanDiagnosticsContractTest(unittest.TestCase):
    def test_diagnostics_are_disabled_unless_exact_opt_in(self):
        helper = re.search(
            r"static int worker_span_diag_enabled\(void\)\s*\{(.*?)\n\}",
            SOURCE,
            re.S,
        )
        self.assertIsNotNone(helper)
        self.assertIn('getenv("ATOK_SPAN_DIAG")', helper.group(1))
        self.assertIn('strcmp(value,"1")==0', helper.group(1))

    def test_logger_only_accepts_fixed_event_and_reason_labels(self):
        helper = re.search(
            r"static void worker_span_diag\(const char \*event,const char \*reason\)"
            r"\s*\{(.*?)\n\}",
            SOURCE,
            re.S,
        )
        self.assertIsNotNone(helper)
        body = helper.group(1)
        self.assertIn('fprintf(stderr,"ATOK_SPAN_DIAG event=%s reason=%s\\n",event,reason)', body)
        self.assertEqual(body.count("%s"), 2)
        self.assertNotIn("word", body)
        self.assertNotIn("path", body)

    def test_publish_and_q27_failure_branches_have_fixed_reasons(self):
        for reason in (
            "root_published",
            "root_publish_failed",
            "link_root_ready",
            "lease_slot_invalid",
            "lease_capability_missing",
            "lease_acquire_failed",
            "root_or_request_mismatch",
            "lease_revalidate_failed",
            "lease_capture_failed",
            "captured_source_invalid",
            "source_path_copy_failed",
            "search_sequence_invalid",
            "chain_sequence_invalid",
            "chain_search_failed",
            "search_failed",
            "unexpected_output_before_restore",
            "unexpected_output_after_restore",
            "name",
            "body",
            "identity",
            "invalid",
            "copy",
            "resource_collection_failed",
            "resource_identity_invalid",
            "restore_failed",
            "restore_sequence_invalid",
            "input_state_changed",
            "audio_send_failed",
        ):
            with self.subTest(reason=reason):
                self.assertIn(f'worker_span_diag("q', SOURCE)
                self.assertIn(f'"{reason}"', SOURCE)
        self.assertIn('const char *diag_reason="unspecified"', SOURCE)
        self.assertIn('if(err==E_STATE)worker_span_diag("q27",diag_reason)', SOURCE)
        self.assertNotIn('strcmp(diag_reason,', SOURCE)

    def test_empty_name_recovery_uses_verified_root_path_without_reason_string_control(self):
        self.assertIn("dictionary_ops.read_title(&hit_name,&root_path)", SOURCE)
        self.assertIn("int entry_reason_set=0;", SOURCE)
        self.assertIn("int entry_valid=0;", SOURCE)
        self.assertNotIn("entry_unavailable", SOURCE)


if __name__ == "__main__":
    unittest.main()
