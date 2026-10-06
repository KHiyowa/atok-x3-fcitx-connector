#!/usr/bin/env python3
"""Qt offscreen form -> single dedicated real worker, isolated fresh store."""
import argparse
import json
import pathlib
import sys
import time
import uuid
import subprocess
import contextlib
ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/settings'))
from qt_settings import QApplication, SettingsWindow, WorkerBackend, BrokerBackend
from check_worker import worker, assets


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('schema', type=pathlib.Path)
    p.add_argument('policy', type=pathlib.Path)
    p.add_argument('--broker', action='store_true')
    args = p.parse_args()
    app = QApplication([])
    tag = 'qt-settings-' + uuid.uuid4().hex[:12]
    store = assets() / 'connector-stores' / tag
    assert not store.exists()
    doc = json.loads(args.schema.read_text())

    @contextlib.contextmanager
    def backend_for(path):
        if not args.broker:
            backend = WorkerBackend(path)
            try:
                yield backend
            finally:
                backend.close()
            return
        command = ['docker', 'run', '--rm', '--pull=never', '--network=none', '--read-only',
                   '--cap-drop=ALL', '--security-opt=no-new-privileges', '--user=1000:1000',
                   '--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000', '--env=HOME=/tmp',
                   '--mount', f'type=bind,source={ROOT},target=/work,readonly',
                   '--mount', f'type=bind,source={path.parent},target=/ipc',
                   'atok-x3-fcitx5:26.04', '/work/build/fcitx5/test_fcitx_ipc',
                   '--settings-service', '/ipc/worker.sock', '/ipc/manager.sock', '/ipc/finished']
        process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        backend = None
        try:
            deadline = time.monotonic() + 10
            while not (path.parent / 'finished.ready').exists():
                if process.poll() is not None or time.monotonic() > deadline:
                    raise RuntimeError('headless addon did not become ready')
                time.sleep(.02)
            backend = BrokerBackend(path.parent / 'manager.sock')
            yield backend
            backend.close(); backend = None
            (path.parent / 'finished').write_text('Qt restored the original value\n')
            output, _ = process.communicate(timeout=10)
            print(output)
            assert process.returncode == 0
        finally:
            if backend:
                backend.close()
            if process.poll() is None:
                process.terminate(); process.wait(timeout=10)

    def wait(window):
        deadline = time.monotonic() + 10
        while window.thread is not None:
            app.processEvents()
            if time.monotonic() > deadline:
                raise RuntimeError('Qt asynchronous operation deadline')
            time.sleep(.001)
        if window.original is None:
            raise RuntimeError(window.status.text())

    with worker(tag, policy=args.policy, store=store) as path, backend_for(path) as backend:
        window = SettingsWindow(doc, backend); window.show()
        window.start(backend.read); wait(window)
        original = window.original['items'][0]['value']
        control = window.controls[0]
        new_index = 1 - control.currentIndex()
        assert new_index in (0, 1)
        # The rebuilt radio keeps the legacy UI label (ローマ字入力/カナ入力);
        # value identity is the backend enum label at the same position (sec.4).
        changed = window.original['items'][0]['enum'][new_index]['label']
        control.setCurrentIndex(new_index)
        window.apply(); wait(window)
        assert window.original['items'][0]['value'] == changed
        assert not window.draft
        restore_index = next(i for i, c in enumerate(window.original['items'][0]['enum'])
                             if c['label'] == original)
        window.controls[0].setCurrentIndex(restore_index)
        window.apply(); wait(window)
        assert window.original['items'][0]['value'] == original
        window.close()
    with worker(tag+'-restart', policy=args.policy, store=store) as path:
        backend = WorkerBackend(path)
        assert backend.read()['items'][0]['value'] == original
        backend.close()
    print(f'PASS Qt6 generated form / asynchronous read-apply / restore / restart; store={store}')


if __name__ == '__main__':
    main()
