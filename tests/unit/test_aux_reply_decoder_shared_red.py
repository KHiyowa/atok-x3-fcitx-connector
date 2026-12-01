"""One Big-Endian AUX_REPLY envelope decoder, not five copies."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
HELPERS = (ROOT / 'src' / 'fcitx5' / 'engine_internal_helpers.h').read_text()
ENGINE = (ROOT / 'src' / 'fcitx5' / 'engine.cpp').read_text()
LABELS = (ROOT / 'src' / 'fcitx5' / 'candidate_key_labels.h').read_text()
AUX = (ROOT / 'src' / 'fcitx5' / 'aux_service.cpp').read_text()

# The per-byte big-endian word reads that each private copy carried.
PATTERNS = ('b[off+1]', 'p[off+1]')


class AuxReplyDecoderShared(unittest.TestCase):
    def test_the_shared_envelope_decoder_exists(self):
        self.assertIn('class AuxReplyEnvelope', HELPERS,
                      'the envelope header/UTF-16 decode must live in the shared header')

    def test_no_private_offset_walks_remain(self):
        for name, source in (('engine.cpp', ENGINE),
                             ('candidate_key_labels.h', LABELS),
                             ('aux_service.cpp', AUX)):
            for pattern in PATTERNS:
                self.assertNotIn(pattern, source,
                                 name + ' must decode through AuxReplyEnvelope')


if __name__ == '__main__':
    unittest.main()
