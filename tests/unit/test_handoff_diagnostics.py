"""A default handoff refusal must identify its actual blocking conditions."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class HandoffDiagnostics(unittest.TestCase):
    def test_default_deferred_log_contains_every_gate_without_input_text(self):
        source = (ROOT / 'src/fcitx5/engine.cpp').read_text()
        start = source.index('FCITX_INFO() << "ATOK context handoff deferred')
        statement = source[start:source.index(';', start)]
        for label in ('handoffReady=', 'created=', 'busy=', 'resetChecking=',
                      'compositionActive=', 'deferredKeys=', 'modeQueryPending=', 'auxSavePending='):
            with self.subTest(label=label):
                self.assertIn(label, statement)
        for text_access in ('toString(', '.utf8', 'commitString(', 'preedit().'):
            self.assertNotIn(text_access, statement)


if __name__ == '__main__':
    unittest.main()
