"""Compile and exercise native spawning with a synthetic worker, in Docker."""
from pathlib import Path
import os
import subprocess
import socket
import struct
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeWorkerPort(unittest.TestCase):
    def test_native_mock_speaks_current_create_focus_protocol(self):
        with tempfile.TemporaryDirectory(prefix='nwmock-') as temporary:
            path = Path(temporary) / 'worker.sock'
            process = subprocess.Popen([sys.executable, str(ROOT / 'tests/fcitx5/mock_native_worker.py'),
                                        '/synthetic/LE', str(path), '--native-store', temporary],
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            try:
                deadline = time.monotonic() + 3
                while not path.exists() and process.poll() is None and time.monotonic() < deadline:
                    time.sleep(.01)
                self.assertTrue(path.exists(), 'native mock must start using current IPC imports')
                with socket.socket(socket.AF_UNIX) as peer:
                    peer.settimeout(2)
                    peer.connect(str(path))
                    for request, kind, payload in [(1, 1, b''), (2, 2, struct.pack('!I', 1))]:
                        peer.sendall(struct.pack('!5I', 16 + len(payload), 3, kind, request, 1) + payload)
                        data = b''
                        while len(data) < 24:
                            block = peer.recv(24 - len(data))
                            self.assertTrue(block, 'native mock closed before current DONE')
                            data += block
                        self.assertEqual(struct.unpack('!6I', data), (20, 3, 105, request, 1, 0))
                self.assertEqual(process.wait(timeout=3), 0)
            finally:
                if process.poll() is None:
                    process.terminate()
                process.communicate(timeout=3)

    def test_current_cli_without_removed_policy_and_owned_child_cleanup(self):
        with tempfile.TemporaryDirectory(prefix='nwport-') as temporary:
            base = Path(temporary)
            runtime, data = base / 'run', base / 'data'
            runtime.mkdir(mode=0o700)
            data.mkdir(mode=0o700)
            worker = base / 'mock-worker'
            record = base / 'argv'
            worker.write_text(f'#!{sys.executable}\n'
                              'import json, os, socket, sys, time\n'
                              's=socket.socket(socket.AF_UNIX)\n'
                              's.bind(sys.argv[2]); os.chmod(sys.argv[2], 0o600)\n'
                              'open(os.environ["PORT_RECORD"], "w").write(json.dumps(sys.argv[1:]))\n'
                              'time.sleep(30)\n')
            worker.chmod(0o700)
            le = base / 'synthetic-le'
            le.write_bytes(b'not-a-product')
            source = base / 'check.cpp'
            source.write_text('''#include "native_worker.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>
int main() {
    atok::NativeWorker worker;
    std::string error;
    if (!worker.start(error)) {
        std::fprintf(stderr, "native worker start failed: %s\\n", error.c_str());
        return 1;
    }
    assert(worker.start(error));
    for (int i=0; i<200 && !worker.ready() && !worker.exited(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    assert(worker.ready());
    worker.stop();
    assert(worker.exited());
}
''')
            binary = base / 'check'
            subprocess.run(['g++', '-std=c++20', '-pthread', '-I', str(ROOT / 'src/fcitx5'),
                            str(source), str(ROOT / 'src/fcitx5/native_worker.cpp'), '-o', str(binary)], check=True)
            env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), XDG_DATA_HOME=str(data),
                       HOME=str(base), ATOKX3_NATIVE_WORKER=str(worker),
                       ATOKX3_LE_MODULE=str(le), PORT_RECORD=str(record))
            env.pop('ATOKX3_SETTINGS_POLICY', None)
            subprocess.run([str(binary)], env=env, timeout=15, check=True)
            import json
            argv = json.loads(record.read_text())
            self.assertEqual(argv[:1], [str(le)])
            # Each spawn must use a private per-generation socket directory
            # beneath the validated private runtime root, never the fixed
            # legacy path a stale worker could have left behind.
            socket_path = Path(argv[1])
            self.assertNotEqual(str(socket_path), str(runtime / 'atokx3/worker.sock'))
            self.assertEqual(socket_path.name, 'worker.sock')
            generation = socket_path.parent
            self.assertEqual(generation.parent, runtime / 'atokx3')
            self.assertTrue(generation.name.startswith('generation-'))
            root = (runtime / 'atokx3').lstat()
            self.assertEqual(root.st_uid, os.geteuid())
            self.assertEqual(root.st_mode & 0o077, 0)
            self.assertEqual(argv[2:], ['--native-store', str(data / 'atokx3/le-store')])


if __name__ == '__main__':
    unittest.main()
