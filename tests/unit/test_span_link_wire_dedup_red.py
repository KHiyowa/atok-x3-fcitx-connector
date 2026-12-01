"""The span-link word rule must live in one place per translation unit."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
SOURCE = (ROOT / 'src' / 'ipc' / 'span_link_wire.c').read_text()


class SpanLinkWireDedup(unittest.TestCase):
    def test_forbidden_character_rule_appears_once(self):
        # The `* ? " < > |` rejection set and the 分類 colon exception must
        # not be re-implemented for the byte-wise big-endian decode path.
        self.assertEqual(SOURCE.count("c == '*'"), 1,
                        'span_link_wire.c re-implements the word rule')
        self.assertEqual(SOURCE.count('0x5206'), 1,
                        'span_link_wire.c re-implements the colon exception')

    def test_big_endian_decode_uses_the_shared_validator(self):
        decode = SOURCE[SOURCE.index('int span_link_query_decode'):]
        self.assertIn('word_units_valid(', decode,
                      'the big-endian decode must call the shared validator')


if __name__ == '__main__':
    unittest.main()
