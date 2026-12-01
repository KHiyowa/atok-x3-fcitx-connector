"""The user-dictionary settings conversion must share the 32768-unit bound."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
MAIN = (ROOT / 'src' / 'worker' / 'main.c').read_text()


class UserDicConversionBound(unittest.TestCase):
    def test_userdic_branch_uses_the_bounded_conversion(self):
        start = MAIN.index('userdic_found==0')
        end = MAIN.index('allocated[(*emitted)++]=userdic_units', start)
        branch = MAIN[start:end]
        self.assertIn('utf8_to_units_bounded', branch,
                      'the user dictionary UTF-8 conversion must be bounded')
        self.assertNotIn('utf8_to_units(', branch,
                         'the unbounded conversion must not remain here')


if __name__ == '__main__':
    unittest.main()
