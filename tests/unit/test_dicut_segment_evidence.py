"""Single-bunsetsu evidence needs active-range and navigation observations."""
import importlib.util
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[2]


class SegmentEvidence(unittest.TestCase):
    def load(self):
        spec = importlib.util.spec_from_file_location('dicut_registration', ROOT / 'tools/probe/run_dicut_registration.py')
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module

    def snapshot(self, feedback, word='仮名語'):
        return {'preedit': word, 'feedback': feedback, 'caret': len(feedback),
                'candidates': [word]}

    def test_whole_active_unit_survives_both_bunsetsu_navigation_directions(self):
        module = self.load()
        active = self.snapshot([1, 1, 1])
        evidence = module.one_segment_evidence('仮名語', active, active, active)
        self.assertTrue(evidence['verified'])
        self.assertEqual(evidence['segment_count'], 1)
        self.assertNotEqual(evidence['source'], 'commit_text_only')
        self.assertTrue(evidence['observations'])

    def test_equal_text_with_a_partial_or_missing_active_range_is_not_proof(self):
        module = self.load()
        active = self.snapshot([1, 1, 1])
        for feedback in ([1, 1, 2], [2, 2, 2], [], [1]):
            partial = self.snapshot(feedback)
            self.assertFalse(module.one_segment_evidence('仮名語', partial, active, active)['verified'])
        partial = self.snapshot([2, 1, 1])
        self.assertFalse(module.one_segment_evidence('仮名語', active, partial, active)['verified'])
        self.assertFalse(module.one_segment_evidence('仮名語', active, active, partial)['verified'])

    def test_utf16_units_not_unicode_character_count(self):
        module = self.load()
        word = '仮😀'
        active = self.snapshot([1, 1, 1], word)
        self.assertTrue(module.one_segment_evidence(word, active, active, active)['verified'])
        truncated = self.snapshot([1, 1], word)
        self.assertFalse(module.one_segment_evidence(word, truncated, active, active)['verified'])


if __name__ == '__main__':
    unittest.main()
