"""A worker failure must schedule automatic recovery, not latch forever."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]
ENGINE = (ROOT / 'src' / 'fcitx5' / 'engine.cpp').read_text()


def function_body(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 0
    for index in range(brace, len(source)):
        if source[index] == '{':
            depth += 1
        elif source[index] == '}':
            depth -= 1
            if depth == 0:
                return source[start:index + 1]
    raise AssertionError('unterminated body for ' + signature)


class WorkerFailureRetry(unittest.TestCase):
    def test_failure_arms_an_automatic_retry(self):
        body = function_body(ENGINE, 'void Engine::failure(')
        self.assertIn('armWorkerRetry()', body,
                      'failure() must schedule an automatic worker retry')

    def test_retry_timer_runs_on_the_event_loop_with_capped_backoff(self):
        body = function_body(ENGINE, 'void Engine::armWorkerRetry()')
        self.assertIn('addTimeEvent', body,
                      'the retry must run on the Fcitx event loop')
        self.assertIn('std::min', body,
                      'the retry backoff must be capped')
        # A stopped fcitx5 time source cannot be re-armed and must not be
        # destroyed from inside its own callback: armWorkerRetry replaces the
        # old source outside the callback and never touches it from within.
        self.assertIn('workerRetryTimer_.reset()', body,
                      'a stopped retry timer must be replaced, not re-armed')
        self.assertIn('workerRetryInCallback_', body,
                      'the retry timer must not be replaced from its own callback')
        header = (ROOT / 'src' / 'fcitx5' / 'engine.h').read_text()
        self.assertIn('workerRetryInCallback_', header)

    def test_restart_reaps_without_blocking_and_reuses_startup(self):
        body = function_body(ENGINE, 'bool Engine::restartWorker(')
        self.assertIn('exited()', body,
                      'the retry must reap the old worker without waiting')
        self.assertNotIn('stop()', body,
                         'the retry must not block the event thread on stop()')
        self.assertIn('startSession(', body,
                      'the retry must reuse the ordinary session startup')
        self.assertIn('failed_=false', body,
                      'the retry must clear the permanent failure latch')

    def test_activate_retries_instead_of_refusing_forever(self):
        body = function_body(ENGINE, 'void Engine::activate(')
        self.assertIn('restartWorker(', body,
                      'a fresh activation must be able to revive the worker')
        startup = function_body(ENGINE, 'bool Engine::startSession(')
        self.assertIn('nextSession_', startup,
                      'session startup must stay in the shared helper')

    def test_startup_timeout_waits_for_activation_not_a_timer(self):
        # A worker that never becomes ready must not be respawned forever by
        # a timer; the next activation is the retry point (activate() calls
        # restartWorker), matching the bounded failure path pinned by the
        # native startup timeout CTest.
        body = function_body(ENGINE, 'bool Engine::startSession(')
        timeout = body[body.index('failed to become ready'):]
        timeout = timeout[:timeout.index('return false')]
        self.assertNotIn('armWorkerRetry()', timeout,
                         'a never-ready worker must not be respawned on a timer')

    def test_failed_attempts_grow_and_ready_resets_the_backoff(self):
        body = function_body(ENGINE, 'void Engine::armWorkerRetry()')
        self.assertIn('setNextInterval', body,
                      'a failed attempt must re-arm the retry timer')
        self.assertIn('workerRetryDelay_*2', body,
                      'consecutive failed attempts must grow the delay')
        startup = function_body(ENGINE, 'bool Engine::startSession(')
        self.assertIn('workerRetryDelay_=1000000', startup,
                      'a worker that becomes ready resets the retry backoff')


if __name__ == '__main__':
    unittest.main()
