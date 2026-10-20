#!/usr/bin/env python3
"""Run the current v3 worker through its native supervisor in a private scratch."""
import os
import pathlib
import pwd
import signal
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from ipc_client import Client, CREATE, FOCUS, STOP, integers


def main():
    if len(sys.argv) != 4:
        raise SystemExit("usage: check_native_worker.py SUPERVISOR WORKER LE_MODULE")
    supervisor, worker, le = map(pathlib.Path, sys.argv[1:])
    if os.getuid() != 1000:
        raise SystemExit("native worker integration fixture requires UID=1000")
    pathlib.Path("/tmp/opencode").mkdir(mode=0o700, parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="/tmp/opencode", prefix="native-worker-") as temporary:
        scratch = pathlib.Path(temporary)
        home, data = scratch / "home", scratch / "data"
        home.mkdir(mode=0o700)
        data.mkdir(mode=0o700)
        env = os.environ.copy()
        env.update({"HOME": str(home), "XDG_DATA_HOME": str(data),
                    "ATOKX3_NATIVE_WORKER": str(worker), "ATOKX3_LE_MODULE": str(le)})
        process = subprocess.Popen([str(supervisor)], text=True, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT, env=env, bufsize=1,
                                   start_new_session=True)
        client = None
        try:
            line = process.stdout.readline().strip()
            if not line.startswith("READY "):
                output, _ = process.communicate(timeout=5)
                raise RuntimeError("native worker did not report READY: " + line + output)
            client = Client(line.split(" ", 1)[1])
            client.request(CREATE, 1)
            client.request(FOCUS, 1, integers(1))
            client.type(1, "kanji")
            client.key(1, 32, 32)
            client.key(1, 32, 32)
            commits = client.key(1, 10, 10)
            assert any(item[2] == "漢字" for item in commits), commits
            client.request(STOP)
            client.close()
            client = None
            output, _ = process.communicate(timeout=15)
            if process.returncode:
                raise RuntimeError("native worker supervisor failed:\n" + output)
            store = data / "atokx3/le-store"
            assert store.is_dir() and store.stat().st_mode & 0o77 == 0
            assert not (store / "users" / pwd.getpwuid(os.getuid()).pw_name / "atokx3.aen").is_symlink()
            assert not pathlib.Path("/var/lib/iiim/le/atokx3/users").exists()
            print("PASS native worker current CREATE/FOCUS/KEY/STOP; private scratch store")
        finally:
            if client is not None:
                client.close()
            if process.poll() is None:
                os.killpg(process.pid, signal.SIGTERM)
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, signal.SIGKILL)
                    process.wait(timeout=3)


if __name__ == "__main__":
    main()
