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
