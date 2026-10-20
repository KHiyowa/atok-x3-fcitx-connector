"""The Fcitx event loop must never sleep while diagnosing a worker exit."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeLifecycleDiagnostics(unittest.TestCase):
    def test_engine_exit_observation_is_nonblocking(self):
        source = (ROOT / 'src/fcitx5/engine.cpp').read_text()
        self.assertTrue('std::this_thread::sleep_for' not in source,
                        'child exit observation must use nonblocking event-loop callbacks, not sleep on Fcitx UI thread')


if __name__ == '__main__':
    unittest.main()
