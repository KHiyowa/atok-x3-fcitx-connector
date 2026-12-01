"""The settings-refresh gate must not outlive a freshly created session."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
MAIN = (ROOT / 'src' / 'worker' / 'main.c').read_text()


class RefreshPoisonLifetime(unittest.TestCase):
    def test_create_success_clears_the_refresh_gate(self):
        # A session created after a failed live reload sees fresh settings,
        # so the whole-worker gate must be released for it.  Which create
        # roles may clear the gate is pinned by the dispatch fixture.
        start = MAIN.index('else if (host_create(m->session)<0) err=E_ENGINE;')
        end = MAIN.index('} else if (!s) err=E_SESSION;', start)
        self.assertIn('refresh_poison=0', MAIN[start:end],
                      'a newly created session must clear the refresh gate')


if __name__ == '__main__':
    unittest.main()
