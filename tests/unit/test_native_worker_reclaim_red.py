"""An unresponsive native worker must be reclaimed without blocking."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class NativeWorkerReclaim(unittest.TestCase):
    def test_terminate_is_bounded_and_reclaims_later(self):
        with tempfile.TemporaryDirectory(prefix="native-reclaim-") as temporary:
            base = Path(temporary)
            runtime, data = base / "runtime", base / "data"
            runtime.mkdir(mode=0o700)
            data.mkdir(mode=0o700)
            worker = base / "mock-worker"
            # The peer survives SIGTERM, so only an escalation to SIGKILL can
            # end it.  A supervisor that waits for the child inline would block.
            worker.write_text(
                f"#!{sys.executable}\n"
                "import os,signal,socket,sys,time\n"
                "signal.signal(signal.SIGTERM, signal.SIG_IGN)\n"
                "s=socket.socket(socket.AF_UNIX)\n"
                "s.bind(sys.argv[2]);os.chmod(sys.argv[2],0o600);s.listen(1)\n"
                "time.sleep(30)\n"
            )
            worker.chmod(0o700)
            le = base / "mock-le"
            le.write_text("not executed")
            source = base / "reclaim.cpp"
            source.write_text(r'''#include "native_worker.h"
#include <cerrno>
#include <chrono>
#include <iostream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
using Steady = std::chrono::steady_clock;
static long long microseconds(Steady::time_point from) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Steady::now()-from).count();
}
int main() {
    atok::NativeWorker worker;
    std::string error;
    if (!worker.start(error)) { std::cerr<<"start: "<<error<<'\n'; return 1; }
    for (int i=0; i<600 && !worker.ready() && !worker.exited(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if (!worker.ready()) { std::cerr<<"worker never became ready\n"; return 2; }
    const auto path=worker.socketPath();
    const auto directory=path.substr(0,path.rfind('/'));
    const pid_t child=worker.pid();
    if (child<=0) { std::cerr<<"worker pid missing\n"; return 3; }

    // 1. Requesting termination must return promptly even when the child
    //    ignores SIGTERM: the caller is the Fcitx event thread.
    const auto requested=Steady::now();
    worker.terminate();
    const long long requestCost=microseconds(requested);
    if (requestCost>50000) {
        std::cerr<<"terminate() blocked for "<<requestCost<<"us\n"; return 4;
    }
    if (!worker.terminating()) { std::cerr<<"terminate() left no reclamation pending\n"; return 5; }
    if (worker.exited()) { std::cerr<<"SIGTERM-ignoring child reported as exited\n"; return 6; }

    // 2. A previous worker that is still unreclaimed must not be replaced.
    std::string busy;
    if (worker.start(busy)) { std::cerr<<"start() replaced an unreclaimed worker\n"; return 7; }

    // 3. The event-loop driver escalates and reclaims without ever blocking:
    //    each poll is a WNOHANG observation, so every pass stays short.
    long long worstPoll=0;
    bool reclaimed=false;
    const auto deadline=Steady::now()+std::chrono::seconds(4);
    while (Steady::now()<deadline) {
        const auto poll=Steady::now();
        if (worker.exited()) { reclaimed=true; break; }
        const long long cost=microseconds(poll);
        if (cost>worstPoll) worstPoll=cost;
        if (microseconds(requested)>300000) worker.escalate();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (!reclaimed) { std::cerr<<"unresponsive worker was never reclaimed\n"; return 8; }
    if (worstPoll>50000) { std::cerr<<"a reclaim poll blocked for "<<worstPoll<<"us\n"; return 9; }
    if (worker.terminating()) { std::cerr<<"reclaim left a pending reclamation\n"; return 10; }
    struct stat remaining{};
    if (lstat(path.c_str(),&remaining)==0) {
        std::cerr<<"reclaim retained the worker socket\n"; return 11;
    }
    if (lstat(directory.c_str(),&remaining)==0) {
        std::cerr<<"reclaim retained the worker generation\n"; return 12;
    }
    int status=0;
    if (waitpid(child,&status,WNOHANG)>0 || errno!=ECHILD) {
        std::cerr<<"reclaim did not reap the worker\n"; return 13;
    }

    // 4. Once reclaimed, a new worker may start.
    std::string fresh;
    if (!worker.start(fresh)) { std::cerr<<"start() failed after reclaim: "<<fresh<<'\n'; return 14; }
    worker.stop();
    return 0;
}
''')
            binary = base / "reclaim"
            subprocess.run(
                ["g++", "-std=c++20", "-pthread", "-I", str(ROOT / "src/fcitx5"),
                 str(source), str(ROOT / "src/fcitx5/native_worker.cpp"),
                 "-o", str(binary)], check=True)
            env = dict(os.environ, XDG_RUNTIME_DIR=str(runtime),
                       XDG_DATA_HOME=str(data), HOME=str(base),
                       ATOKX3_NATIVE_WORKER=str(worker), ATOKX3_LE_MODULE=str(le))
            env.pop("ATOK_IPC_DIAG", None)
            result = subprocess.run(
                [str(binary)], env=env, text=True, capture_output=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
