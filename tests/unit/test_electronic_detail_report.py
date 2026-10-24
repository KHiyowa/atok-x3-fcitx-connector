"""Offline report collection: no GUI, real journal, or product data required."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "electronic_detail_report", ROOT / "tools/probe/collect_electronic_detail.py")
REPORT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(REPORT)


class ElectronicDetailReportTest(unittest.TestCase):
    def test_anchor_metadata_is_bounded_content_private_and_roundtrips(self):
        raw = (
            "ATOK detail component=anchor event=state frontend=wayland ui=classicui "
            "eligible=1 connections=1 mapped=1 panel_empty=1 time_us=123456 "
            "title=SECRET text=SECRET"
        )
        lines = REPORT.sanitize_journal(raw)
        self.assertEqual(len(lines), 1)
        self.assertIn("mapped=1", lines[0])
        self.assertNotIn("SECRET", lines[0])
        with tempfile.TemporaryDirectory() as tmp:
            result = REPORT.write_report(tmp, lines, "29300db")
            self.assertIn("component=anchor", (Path(result) / "diagnostics.log").read_text())
        for old, new in (("ui=classicui", "ui=SECRET"),
                         ("frontend=wayland", "frontend=SECRET"),
                         ("connections=1", "connections=33"),
                         ("mapped=1", "mapped=2"),
                         ("eligible=1", "eligible=-1"),
                         ("panel_empty=1 ", "")):
            self.assertEqual(REPORT.sanitize_journal(raw.replace(old, new)), [])
        self.assertEqual(REPORT.sanitize_journal(raw + " mapped=0"), [])

    def test_cursor_diagnostics_preserve_coordinate_space_without_content(self):
        raw = (
            "ATOK detail component=cursor event=sample reason=end frontend=wayland "
            "coordinate_space=unspecified relative_rect=0 scale=1.25 rect_valid=1 "
            "rect_x=-120 rect_y=240 rect_width=2 rect_height=18 session=1 focus=1 "
            "displayed=0 snapshot_valid=1 snapshot_visible=0 time_us=123456 "
            "title=SECRET text=SECRET display_name=SECRET"
        )
        lines = REPORT.sanitize_journal(raw)
        self.assertEqual(len(lines), 1)
        for expected in ("frontend=wayland", "coordinate_space=unspecified",
                         "rect_x=-120", "scale=1.25", "time_us=123456"):
            self.assertIn(expected, lines[0])
        self.assertNotIn("SECRET", lines[0])
        with tempfile.TemporaryDirectory() as tmp:
            result = REPORT.write_report(tmp, lines, "1ce77cf")
            saved = (Path(result) / "diagnostics.log").read_text()
            self.assertIn("component=cursor", saved)
            self.assertIn("scale=1.25", saved)
            self.assertNotIn("SECRET", saved)
        relative = raw.replace("coordinate_space=unspecified relative_rect=0",
                               "coordinate_space=relative relative_rect=1")
        self.assertIn("coordinate_space=relative", REPORT.sanitize_journal(relative)[0])

    def test_cursor_diagnostics_reject_unsafe_or_incomplete_geometry(self):
        common = (
            "ATOK detail component=cursor event=sample reason=end frontend=dbus "
            "coordinate_space=relative relative_rect=1 scale=1.25 rect_valid=1 "
            "rect_x=120 rect_y=240 rect_width=2 rect_height=18 session=1 focus=1 "
            "displayed=0 snapshot_valid=1 snapshot_visible=0 time_us=123456"
        )
        for bad in (
            common.replace("frontend=dbus", "frontend=SECRET"),
            common.replace("coordinate_space=relative", "coordinate_space=global"),
            common.replace("rect_x=120", "rect_x=10000001"),
            common.replace("rect_x=120", "rect_x=" + "9" * 5000),
            common.replace("rect_width=2", "rect_width=-1"),
            common.replace("scale=1.25", "scale=nan"),
            common.replace("scale=1.25", "scale=inf"),
            common.replace("scale=1.25", "scale=0"),
            common.replace("scale=1.25", "scale=17"),
            common.replace("rect_height=18 ", ""),
            common + " rect_x=12",
        ):
            self.assertEqual(REPORT.sanitize_journal(bad), [], bad)

    def test_placement_and_heartbeat_diagnostics_survive_report_roundtrip(self):
        placement = (
            "ATOK detail component=viewer event=placement status=fixed reason=no-lease "
            "backend=layer source=kwin window_id=0 candidate_x=0.00 candidate_y=0.00 "
            "candidate_width=0.00 candidate_height=0.00 work_x=0.00 work_y=0.00 "
            "work_width=1920.00 work_height=1080.00 viewer_width=280.00 viewer_height=420.00 "
            "margin_x=12.00 margin_y=12.00 title=SECRET"
        )
        heartbeat = "ATOK detail component=engine event=retain reason=hidden_heartbeat session=1 displayed=1 time_us=123456"
        lines = REPORT.sanitize_journal(placement + "\n" + heartbeat)
        self.assertEqual(len(lines), 2)
        with tempfile.TemporaryDirectory() as tmp:
            result = REPORT.write_report(tmp, lines, "1ce77cf")
            text = (Path(result) / "diagnostics.log").read_text()
            self.assertIn("event=placement", text)
            self.assertIn("reason=hidden_heartbeat", text)
            self.assertNotIn("SECRET", text)
        for invalid in (
            placement.replace("reason=no-lease", "reason=SECRET"),
            placement.replace("work_width=1920.00", "work_width=nan"),
            placement.replace("viewer_width=280.00", "viewer_width=-1"),
            placement.replace("candidate_x=0.00", "candidate_x=-10000001"),
            placement + " margin_x=1",
        ):
            self.assertEqual(REPORT.sanitize_journal(invalid), [])

    def test_placement_manual_profile_is_available_without_gui_automation(self):
        import subprocess
        result = subprocess.run(
            ["python3", str(ROOT / "tools/probe/collect_electronic_detail.py"), "--help"],
            text=True, capture_output=True, check=True)
        self.assertIn("--placement", result.stdout)
        self.assertIn("Kate", REPORT.PLACEMENT_STEPS)
        self.assertIn("Konsole", REPORT.PLACEMENT_STEPS)
        self.assertIn("5", REPORT.PLACEMENT_STEPS)

    def test_actual_viewer_lifecycle_shapes_are_collectable(self):
        samples = (
            "ATOK detail component=viewer event=startup backend=layer layer_protocol=1 layer_shell=1 title=SECRET",
            "ATOK detail component=viewer event=show backend=layer visible=1 active=0 title=SECRET",
            "ATOK detail component=viewer event=hidden backend=layer visible=0 active=0 title=SECRET",
        )
        lines = REPORT.sanitize_journal("\n".join(samples))
        self.assertEqual(len(lines), 3)
        self.assertNotIn("SECRET", "\n".join(lines))
        self.assertIn("layer_protocol=1 layer_shell=1", lines[0])
        for invalid in (
            samples[0].replace("layer_shell=1", "layer_shell=2"),
            samples[1].replace("backend=layer", "backend=SECRET"),
            samples[2] + " visible=1",
        ):
            self.assertEqual(REPORT.sanitize_journal(invalid), [])

    def test_placement_interactive_profile_does_not_run_dictionary_trial(self):
        import contextlib
        import io
        from unittest import mock
        with tempfile.TemporaryDirectory() as tmp:
            output = io.StringIO()
            with (mock.patch.object(REPORT, "_git_repo_root", return_value=None),
                  mock.patch.object(REPORT, "_git_head", return_value="1ce77cf"),
                  mock.patch.object(REPORT, "collect_journal", return_value=("", 0, None)),
                  mock.patch.object(REPORT, "_prompt_enter", return_value=True),
                  mock.patch.object(REPORT, "_ask_observation", return_value="not-recorded") as ask,
                  mock.patch.object(REPORT, "_ask_include_observations", return_value=False),
                  contextlib.redirect_stdout(output)):
                result = REPORT.main(["--placement", "--output-dir", tmp])
            self.assertEqual(result, 0)
            self.assertIn("Kate", output.getvalue())
            self.assertNotIn("■ 手順A", output.getvalue())
            old_labels = {label for label, _ in REPORT.OBSERVATIONS}
            self.assertFalse(any(call.args[0] in old_labels for call in ask.call_args_list))

    def test_settings_state_diagnostics_are_strict_and_content_private(self):
        common = (
            "session=1 request=23 generation=7 epoch=2 active=1 focus=1 busy=0 "
            "created=1 failed=0 reset_pending=0 composition_active=0 mode_pending=0 "
            "settings_pending=1 settings_attempted=0 detail_ready=0 deferred_keys=2 helper_available=1"
        )
        for event, reason in (
            ("save_callback", "ok"), ("refresh", "none"),
            ("probe_queued", "ok"), ("probe_done", "not_idle"),
            ("query_queued", "ok"), ("query_done", "invalid_reply"),
            ("gui_open", "ok"), ("gui_blocked", "input_busy"),
            ("client_failure", "worker_failed"),
        ):
            raw = (f"ATOK detail component=settings event={event} reason={reason} {common} "
                   "value=SECRET mode=SECRET path=/SECRET title=SECRET")
            text = "\n".join(REPORT.sanitize_journal(raw))
            self.assertIn(f"component=settings event={event} reason={reason}", text)
            self.assertIn("deferred_keys=2", text)
            self.assertNotIn("SECRET", text)
            self.assertNotIn("mode=", text)
        for invalid in (
            "event=SECRET reason=ok", "event=query_done reason=SECRET",
            "event=query_done reason=ok active=2",
            "event=query_done reason=ok session=-1",
            "event=query_done reason=ok settings_pending=1 settings_pending=0",
        ):
            self.assertEqual(REPORT.sanitize_journal("ATOK detail component=settings " + invalid), [])

    def test_settings_refresh_reason_survives_without_settings_values(self):
        raw = (
            "ATOK detail component=engine event=hide reason=settings_changed "
            "kind=-1 request=0 session=1 generation=2 ordinal=0 ticket=0 "
            "snapshot_valid=1 snapshot_visible=0 snapshot_focused=1 "
            "context_generation=1 displayed=0 value=SECRET path=/SECRET"
        )
        text = "\n".join(REPORT.sanitize_journal(raw))
        self.assertIn("reason=settings_changed", text)
        self.assertNotIn("SECRET", text)
        self.assertNotIn("value=", text)
        self.assertNotIn("path=", text)

    def test_only_content_private_diagnostics_survive(self):
        raw = "\n".join([
            "journal prefix ATOK detail component=engine event=detail_reply reason=reply_received kind=0 request=113 session=1 title=SECRET",
            "journal prefix LE adapter: electronic metadata slot=0 name_empty=1 path_empty=0 enabled=1 usable=0 path=/SECRET",
            "journal prefix dictionary query result=ok count=2 emitted=0 body=SECRET",
            "journal prefix dictionary query result=error stage=prepare count=2 emitted=0",
            "journal prefix unrelated application SECRET",
            "journal prefix ATOK detail component=engine event=display kind=SECRET request=12",
        ])
        lines = REPORT.sanitize_journal(raw)
        text = "\n".join(lines)
        self.assertNotIn("SECRET", text)
        self.assertNotIn("unrelated", text)
        self.assertIn("event=detail_reply", text)
        self.assertIn("kind=0", text)
        self.assertIn("name_empty=1 path_empty=0", text)
        self.assertIn("result=ok count=2 emitted=0", text)
        self.assertIn("stage=prepare", text)

    def test_report_is_unique_and_never_saves_raw_journal(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            first = REPORT.write_report(root, ["dictionary query result=ok count=2 emitted=0"], "43085f1")
            first = Path(first)
            before = {p.name: p.read_bytes() for p in first.iterdir() if p.is_file()}
            second = Path(REPORT.write_report(root, [], "43085f1"))
            self.assertNotEqual(first, second)
            self.assertEqual(before, {p.name: p.read_bytes() for p in first.iterdir() if p.is_file()})
            self.assertIn("43085f1", (first / "REPORT.md").read_text())
            self.assertIn("emitted=0", (first / "diagnostics.log").read_text())
            self.assertIn("0", (second / "REPORT.md").read_text())


if __name__ == "__main__":
    unittest.main()
