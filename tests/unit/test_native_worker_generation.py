"""Interrupted workers must not poison the next login's private socket path."""
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeWorkerGeneration(unittest.TestCase):
    def test_nativeunit_target_runs_generation_regression(self):
        makefile = (ROOT / 'Makefile').read_text()
        target = makefile.split('nativeunit:', 1)[1].split('\ncheck-native-worker:', 1)[0]
        self.assertIn('tests.unit.test_native_worker_generation', target)

    def test_cleanup_preserves_replacement_socket_and_generation_directory(self):
        with tempfile.TemporaryDirectory(prefix='native-pin-') as temporary:
            base = Path(temporary)
            runtime, data = base / 'runtime', base / 'data'
            runtime.mkdir(mode=0o700)
            data.mkdir(mode=0o700)
            worker = base / 'mock-worker'
            worker.write_text(f'#!{sys.executable}\n'
                              'import os,socket,sys,time\n'
                              's=socket.socket(socket.AF_UNIX)\n'
                              's.bind(sys.argv[2]);os.chmod(sys.argv[2],0o600);s.listen(1)\n'
                              'time.sleep(30)\n')
            worker.chmod(0o700)
            le = base / 'mock-le'
            le.write_text('not executed')
            source = base / 'pin.cpp'
            source.write_text(r'''#include "native_worker.h"
#include <chrono>
#include <cstring>
#include <iostream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
int main() {
    for (int mode=0; mode<3; ++mode) {
        atok::NativeWorker worker;
        std::string error;
        if (!worker.start(error)) return 1;
        for (int i=0; i<300 && !worker.ready() && !worker.exited(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (!worker.ready()) return 2;
        auto path=worker.socketPath(), directory=path.substr(0,path.rfind('/'));
        int replacement=-1;
        std::string protectedPath;
        if (mode<2) {
            if (unlink(path.c_str())) return 3;
            replacement=socket(AF_UNIX,SOCK_STREAM,0);
            sockaddr_un address{}; address.sun_family=AF_UNIX;
            std::strcpy(address.sun_path,path.c_str());
            if (bind(replacement,reinterpret_cast<sockaddr *>(&address),sizeof(address)) ||
                chmod(path.c_str(),0600)) return 4;
            protectedPath=path;
        } else {
            if (rename(directory.c_str(),(directory+"-moved").c_str()) ||
                mkdir(directory.c_str(),0700)) return 5;
            protectedPath=directory;
        }
        struct stat original{};
        if (lstat(protectedPath.c_str(),&original)) return 6;
        if (mode==1 && worker.ready()) {
            std::cerr << "ready accepted a different socket inode\n"; return 7;
        }
        worker.stop();
        struct stat remaining{};
        if (lstat(protectedPath.c_str(),&remaining) || remaining.st_ino!=original.st_ino ||
            remaining.st_dev!=original.st_dev) {
            std::cerr << "cleanup removed an unknown replacement, mode=" << mode << '\n'; return 8;
        }
        if (replacement>=0) { close(replacement); unlink(path.c_str()); rmdir(directory.c_str()); }
    }
    return 0;
}
''')
            binary = base / 'pin'
            subprocess.run(['g++', '-std=c++20', '-pthread', '-I', str(ROOT / 'src/fcitx5'),
                            str(source), str(ROOT / 'src/fcitx5/native_worker.cpp'),
                            '-o', str(binary)], check=True)
            env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), XDG_DATA_HOME=str(data),
                       HOME=str(base), ATOKX3_NATIVE_WORKER=str(worker), ATOKX3_LE_MODULE=str(le))
            result = subprocess.run([str(binary)], env=env, text=True, capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_stale_or_live_legacy_socket_is_preserved_and_generations_do_not_collide(self):
        for live in (False, True):
            with self.subTest(live=live), tempfile.TemporaryDirectory(prefix='native-generation-') as temporary:
                base = Path(temporary)
                runtime, data = base / 'runtime', base / 'data'
                runtime.mkdir(mode=0o700)
                data.mkdir(mode=0o700)
                private = runtime / 'atokx3'
                private.mkdir(mode=0o700)
                legacy = private / 'worker.sock'
                listener = socket.socket(socket.AF_UNIX)
                self.addCleanup(listener.close)
                listener.bind(str(legacy))
                legacy.chmod(0o700)
                listener.listen(1)
                if not live:
                    listener.close()
                original_inode = legacy.lstat().st_ino
                sentinel = private / 'unrelated'
                sentinel.write_text('preserve user work')
                worker = base / 'mock-worker'
                worker.write_text(f'#!{sys.executable}\n'
                                  'import os,socket,sys,time\n'
                                  's=socket.socket(socket.AF_UNIX)\n'
                                  's.bind(sys.argv[2]);os.chmod(sys.argv[2],0o600);s.listen(1)\n'
                                  'time.sleep(30)\n')
                worker.chmod(0o700)
                le = base / 'mock-le'
                le.write_text('not executed')
                source = base / 'generation.cpp'
                source.write_text(r'''#include "native_worker.h"
#include <chrono>
#include <iostream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
int main() {
    std::string previous;
    for (int generation=0; generation<2; ++generation) {
        atok::NativeWorker worker;
        std::string error;
        if (!worker.start(error)) { std::cerr << error << '\n'; return 1; }
        for (int i=0; i<300 && !worker.ready() && !worker.exited(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (!worker.ready()) return 2;
        auto path=worker.socketPath();
        if (path==std::string(getenv("XDG_RUNTIME_DIR"))+"/atokx3/worker.sock" || path==previous) return 3;
        struct stat parent{};
        auto directory=path.substr(0,path.rfind('/'));
        if (lstat(directory.c_str(),&parent) || !S_ISDIR(parent.st_mode) ||
            parent.st_uid!=geteuid() || (parent.st_mode&0077)) return 4;
        previous=path;
        worker.stop(); // mock exits by signal and deliberately leaves its socket
        if (!worker.exited()) return 5;
    }
    return 0;
}
''')
                binary = base / 'generation'
                subprocess.run(['g++', '-std=c++20', '-pthread', '-I', str(ROOT / 'src/fcitx5'),
                                str(source), str(ROOT / 'src/fcitx5/native_worker.cpp'),
                                '-o', str(binary)], check=True)
                env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime), XDG_DATA_HOME=str(data),
                           HOME=str(base), ATOKX3_NATIVE_WORKER=str(worker), ATOKX3_LE_MODULE=str(le))
                result = subprocess.run([str(binary)], env=env, text=True, capture_output=True, timeout=15)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertEqual(legacy.lstat().st_ino, original_inode, 'never unlink a pre-existing socket')
                self.assertEqual(sentinel.read_text(), 'preserve user work')


if __name__ == '__main__':
    unittest.main()
