"""Queue overflow and multi-stage Escape must not kill a live session."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
ENGINE = (ROOT / 'src' / 'fcitx5' / 'engine.cpp').read_text()
REPLY = (ROOT / 'src' / 'fcitx5' / 'engine_reply_input.cpp').read_text()
CLIENT = (ROOT / 'src' / 'fcitx5' / 'async_client.cpp').read_text()


class InputQueueAndEscape(unittest.TestCase):
    def test_engine_key_queues_stay_bounded_without_aborting(self):
        # Overflowing the startup or deferred key queues must stop accepting
        # new keys, not abort the whole client. The bounds themselves stay.
        self.assertIn('startupKeys_.size()>=256', ENGINE)
        self.assertIn('deferredKeys_.size()>=256', ENGINE)
        for reason in ('native worker startup input queue limit exceeded',
                       'reset input queue limit exceeded',
                       'input mode query queue limit exceeded'):
            self.assertNotIn(reason, ENGINE,
                             'queue overflow must not abort the session: ' + reason)

    def test_client_transaction_queue_overflow_still_aborts(self):
        # The serialized transaction queue cannot silently drop requests.
        self.assertIn('IPC queue limit exceeded', CLIENT)

    def test_drain_checks_capacity_before_dispatch(self):
        # enqueue() aborts on overflow, so restoring keys after a rejected
        # enqueue is too late. Preserve the queue and stop before that point.
        start = ENGINE.index('void Engine::drainDeferredKeysIfReady')
        drain = ENGINE[start:ENGINE.index('\n}', start)]
        self.assertIn('hasQueueCapacity()', drain)
        self.assertNotIn('std::move(deferredKeys_)', drain)

    def test_handoff_waits_for_active_deferred_drain(self):
        start = ENGINE.index('void Engine::tryResumePendingHandoff')
        handoff = ENGINE[start:ENGINE.index('\n}', start)]
        self.assertIn('drainingDeferredKeys_', handoff)
        activation = ENGINE[ENGINE.index('void Engine::activate('):]
        self.assertIn('drainingDeferredKeys_ || !deferredKeys_.empty()', activation)
        hook = ENGINE[ENGINE.index('client_.setLocalDrainHook'):ENGINE.index(
            'if (const char *helper=', ENGINE.index('client_.setLocalDrainHook'))]
        self.assertLess(hook.index('drainDeferredKeysIfReady()'),
                        hook.index('tryResumePendingHandoff()'))

    def test_reset_escape_is_retried_with_a_bound(self):
        # A candidate window plus an uncommitted span needs more than one
        # Escape; the barrier must retry instead of dying on the first
        # non-clearing snapshot, and the retries must stay bounded.
        self.assertIn('resetEscapeAttempts_', REPLY)
        snapshot_branch = REPLY[REPLY.index('if (resetCancel_ && !resetEmpty_)'):]
        snapshot_branch = snapshot_branch[:snapshot_branch.index('\n        }')]
        self.assertNotIn('client_.abort', snapshot_branch,
                        'the first non-clearing Escape must not abort the session')


if __name__ == '__main__':
    unittest.main()
