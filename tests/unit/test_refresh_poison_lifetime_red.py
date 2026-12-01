"""Settings-refresh failures remain bound to the affected session id."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
MAIN = (ROOT / 'src' / 'worker' / 'main.c').read_text()


class RefreshPoisonLifetime(unittest.TestCase):
    def test_create_success_only_clears_its_own_session_id(self):
        start = MAIN.index('else if (host_create(m->session)<0) err=E_ENGINE;')
        end = MAIN.index('} else if (!s) err=E_SESSION;', start)
        self.assertIn('refresh_poison_clear(m->session)', MAIN[start:end])
        self.assertNotIn('refresh_poison_overflow=0', MAIN[start:end])
        self.assertIn('refresh_poisoned(m->session)', MAIN)

    def test_tracking_overflow_fails_closed_and_is_not_create_cleared(self):
        self.assertIn('refresh_poison_overflow=1', MAIN)
        self.assertIn('if (refresh_poison_overflow) return 1;', MAIN)


if __name__ == '__main__':
    unittest.main()
