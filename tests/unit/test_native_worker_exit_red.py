"""An observed child exit must release its pinned private generation."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeWorkerExit(unittest.TestCase):
    def test_exited_reclaims_generation_without_stop(self):
        with tempfile.TemporaryDirectory(prefix="native-exit-") as temporary:
            base = Path(temporary)
            runtime, data = base / "runtime", base / "data"
            runtime.mkdir(mode=0o700)
            data.mkdir(mode=0o700)
            worker = base / "mock-worker"
            worker.write_text(
                f"#!{sys.executable}\n"
                "import os,socket,sys,time\n"
                "s=socket.socket(socket.AF_UNIX)\n"
                "s.bind(sys.argv[2]);os.chmod(sys.argv[2],0o600);s.listen(1)\n"
                "time.sleep(0.3)\n"
                "sys.exit(3)\n"
            )
            worker.chmod(0o700)
            le = base / "mock-le"
            le.write_text("not executed")
            source = base / "exit.cpp"
            source.write_text(r'''#include "native_worker.h"
#include <cerrno>
#include <chrono>
#include <dirent.h>
#include <iostream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
static int descriptors() {
    DIR *directory=opendir("/proc/self/fd");
    if (!directory) return -1;
    int count=0;
    while (readdir(directory)) ++count;
    closedir(directory);
    return count;
}
int main() {
    atok::NativeWorker worker;
    const int before=descriptors();
    for (int cycle=0; cycle<3; ++cycle) {
        std::string error;
        if (!worker.start(error)) { std::cerr<<error<<'\n'; return 1; }
        for (int i=0; i<200 && !worker.ready() && !worker.exited(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (!worker.ready()) return 2;
        const auto path=worker.socketPath();
        const auto directory=path.substr(0,path.rfind('/'));
        for (int i=0; i<600 && !worker.exited(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (!worker.exited() || !WIFEXITED(worker.exitStatus()) ||
            WEXITSTATUS(worker.exitStatus())!=3) return 3;
        struct stat remaining{};
        if (!lstat(path.c_str(),&remaining) || errno!=ENOENT ||
            !lstat(directory.c_str(),&remaining) || errno!=ENOENT) {
            std::cerr<<"exited() retained its owned generation\n"; return 4;
        }
        if (descriptors()!=before) {
            std::cerr<<"exited() retained generation descriptors\n"; return 5;
        }
    }
    return 0;
}
''')
            binary = base / "exit"
            subprocess.run(
                ["g++", "-std=c++20", "-pthread", "-I", str(ROOT / "src/fcitx5"),
                 str(source), str(ROOT / "src/fcitx5/native_worker.cpp"),
                 "-o", str(binary)], check=True)
            env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime),
                       XDG_DATA_HOME=str(data), HOME=str(base),
                       ATOKX3_NATIVE_WORKER=str(worker), ATOKX3_LE_MODULE=str(le))
            env.pop("ATOK_IPC_DIAG", None)
            result = subprocess.run(
                [str(binary)], env=env, text=True, capture_output=True, timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
