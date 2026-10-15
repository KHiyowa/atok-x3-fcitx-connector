#!/usr/bin/env python3
"""Real-worker regression for idle keepalive and triggered normal input replay.

This test deliberately waits longer than the existing worker timeout. It does
not register anything and does not establish the end-to-end dictionary goal.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import uuid


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tests/ipc'))
from check_worker import worker, Client


def wait_file(path, process, seconds):
    deadline = time.monotonic() + seconds
    while not path.is_file():
        assert process.poll() is None, ('relay exited', process.returncode)
        assert time.monotonic() < deadline, ('missing evidence', str(path))
        time.sleep(0.02)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--relay-binary', type=Path, required=True)
    parser.add_argument('--worker-binary', type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='dicut-post-', dir='/tmp/opencode') as temporary:
        base = Path(temporary)
        baseline, ready = base / 'baseline.json', base / 'ready'
        trigger, post = base / 'trigger', base / 'post.json'
        with worker('dicut-post-driver-' + uuid.uuid4().hex[:12], expected_exit=0,
                    worker_binary=args.worker_binary, allow_dicut_initial_view=True) as socket:
            with (base / 'relay.log').open('x') as log:
                process = subprocess.Popen([str(args.relay_binary.resolve()), str(socket),
                    str(base / 'aux.sock'), 'ka', str(baseline), str(ready), str(trigger), str(post)],
                    stdout=log, stderr=subprocess.STDOUT)
                try:
                    wait_file(ready, process, 10)
                    # Keep a second, empty GUI context alive. A request emits
                    # snapshots for all sessions, not only its request owner.
                    gui = Client(base / 'aux.sock')
                    gui.request(12, 1)
                    # A product GUI may pause while a person edits a word.
                    # Keep the production timeout; the fixture needs heartbeats.
                    time.sleep(12)
                    assert process.poll() is None, 'idle worker connection was not kept alive'
                    trigger.write_text('start\n')
                    wait_file(post, process, 5)
                    report = json.loads(post.read_text())
                    assert report['session'] == 100 and report['source'] == 'LE_IMM_COMMIT'
                    assert [step['key_char'] for step in report['steps']] == [ord('k'), ord('a'), 32, 0xff53, 0xff51, 10]
                    assert [step['modifiers'] for step in report['steps']] == [0, 0, 0, 1, 1, 0], 'ATOK bunsetsu navigation is Shift+arrow; plain arrows resize boundaries'
                    assert report['steps'][1]['snapshot']['preedit'] == 'か', 'empty GUI snapshot replaced normal input state'
                    assert report['steps'][2]['snapshot']['preedit'], 'conversion state must belong to session 100'
                    assert report['steps'][-1]['commits'], 'the actual LE must emit a commit'
                    assert process.wait(timeout=5) == 0
                    gui.close()
                finally:
                    if process.poll() is None:
                        process.terminate()
                        process.wait(timeout=5)
    print('PASS same normal session survives idle timeout and executes triggered conversion/commit')
    print('NOTE: worker exit 0 on clean EOF is not a product STOP/DONE proof')


if __name__ == '__main__':
    main()
