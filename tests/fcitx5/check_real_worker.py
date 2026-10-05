#!/usr/bin/env python3
"""Trusted Docker controller: isolated real LE worker + headless Fcitx client."""
import os
import pathlib
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/probe"))
from external_paths import assets, runtime, test_image, test_library_mounts


def main():
    if sys.argv[1:] not in ([], ['--reset']):
        raise SystemExit('Usage: check_real_worker.py [--reset]')
    reset_test = sys.argv[1:] == ['--reset']
    if os.getuid() != 1000:
        raise SystemExit("Existing worker fixtures require UID 1000")
    external = assets()
    out = ROOT / "build/fcitx5"
    out.mkdir(parents=True, exist_ok=True)
    pathlib.Path("/tmp/opencode").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="atok-fcitx-", dir="/tmp/opencode") as tmp:
        path = pathlib.Path(tmp) / "worker.sock"
        command = [
            "docker", "run", "--rm", "--init", "--pull=never", "--network=none", "--read-only",
            "--cap-drop=ALL", "--security-opt=no-new-privileges", "--pids-limit=32",
            "--memory=256m", "--user=1000:1000", "--ulimit=core=0", "--ulimit=cpu=30",
            "--tmpfs=/tmp:rw,nosuid,nodev,size=16m", "--env=HOME=/tmp",
            "--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000",
        ]
        for source, target in [
            (ROOT, "/work"), (external / "root", "/product"),
            (external / "root/opt/atokx3", "/opt/atokx3"),
            (runtime(), "/opt/atokx3/lib/server"),
            (external / "root/etc/opt/atokx3", "/etc/opt/atokx3"),
            (ROOT / "tools/probe/passwd", "/etc/passwd"),
        ]:
            command += ["--mount", f"type=bind,source={source},target={target},readonly"]
        command += test_library_mounts()
        command += ["--mount", f"type=bind,source={tmp},target=/ipc",
                    "--entrypoint=/lib32/ld-linux.so.2", test_image(),
                    "--library-path", "/lib32:/usr/lib32:/opt/atokx3/lib/server",
                    "/work/build/worker/atok-worker",
                    "/product/usr/lib/iiim/le/atokx3/atokx3.so", "/ipc/worker.sock"]
        with (out / "real-worker.log").open("w") as worker_log:
            process = subprocess.Popen(command, stdout=worker_log, stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + 15
                while not path.exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError("worker did not start; see build/fcitx5/real-worker.log")
                    time.sleep(0.02)
                client = [
                    "docker", "run", "--rm", "--init", "--pull=never", "--network=none", "--read-only",
                    "--cap-drop=ALL", "--security-opt=no-new-privileges", "--user=1000:1000",
                    "--ulimit=core=0", "--pids-limit=32", "--memory=256m",
                    "--tmpfs=/tmp:rw,nosuid,nodev,size=32m,uid=1000,gid=1000", "--env=HOME=/tmp",
                    "--mount", f"type=bind,source={ROOT},target=/work,readonly",
                    "--mount", f"type=bind,source={tmp},target=/ipc,readonly",
                    os.environ.get("ATOK_FCITX_TEST_IMAGE", "atok-x3-fcitx5:resolute"),
                     "/work/build/fcitx5/test_fcitx_ipc", "--real-reset" if reset_test else "--real", "/ipc/worker.sock",
                ]
                with (out / "real-client.log").open("w") as client_log:
                    result = subprocess.run(client, stdout=client_log, stderr=subprocess.STDOUT, timeout=30)
                print((out / "real-client.log").read_text(), end="")
                if result.returncode:
                    raise RuntimeError(f"headless client exit={result.returncode}")
                code = process.wait(timeout=20)
                if code:
                    raise RuntimeError(f"worker exit={code}")
                print("PASS isolated real worker exit=0; no GUI/session settings changed")
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=10)


if __name__ == "__main__":
    main()
