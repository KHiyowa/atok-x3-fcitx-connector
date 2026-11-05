#!/usr/bin/env python3
"""Trusted Docker controller: isolated real LE worker + headless Fcitx client."""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/probe"))
from external_paths import assets, runtime, test_image, test_library_mounts


def main():
    if sys.argv[1:] not in ([], ['--reset'], ['--homonym-cases']) and not (
            len(sys.argv)==4 and sys.argv[1]=='--homonym-group'):
        raise SystemExit('Usage: check_real_worker.py [--reset|--homonym-cases|--homonym-group READING CANDIDATE]')
    reset_test = sys.argv[1:] == ['--reset']
    homonym_cases = sys.argv[1:] == ['--homonym-cases']
    homonym_group = len(sys.argv)>1 and sys.argv[1]=='--homonym-group'
    group_reading,group_candidate=(sys.argv[2],sys.argv[3]) if homonym_group else ('','')
    if os.getuid() != 1000:
        raise SystemExit("Existing worker fixtures require UID 1000")
    external = assets()
    output_override = os.environ.get("ATOK_REAL_WORKER_OUT_DIR")
    out = pathlib.Path(output_override).resolve() if output_override else ROOT / "build/fcitx5"
    if output_override and (out == ROOT or ROOT in out.parents):
        raise SystemExit("Real-worker evidence output must be outside the source repository")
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
        if homonym_cases or homonym_group:
            # This opt-in emits only accepted group counts/outcomes, never text.
            command += ["--env=ATOK_HOMONYM_DIAG=1"]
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
                ]
                client += [os.environ.get("ATOK_FCITX_TEST_IMAGE", "atok-x3-fcitx5:resolute")]
                if homonym_group:
                    client += ["python3", "/work/tests/ipc/check_homonym_group.py", "/ipc/worker.sock",
                               f"--reading={group_reading}",f"--candidate={group_candidate}"]
                else:
                    client += ["/work/build/fcitx5/test_fcitx_ipc",
                               "--real-reset" if reset_test else "--real-homonym-cases" if homonym_cases else "--real",
                               "/ipc/worker.sock"]
                with (out / "real-client.log").open("w") as client_log:
                    result = subprocess.run(client, stdout=client_log, stderr=subprocess.STDOUT, timeout=30)
                print((out / "real-client.log").read_text(), end="")
                if result.returncode:
                    raise RuntimeError(f"headless client exit={result.returncode}")
                code = process.wait(timeout=20)
                if code:
                    raise RuntimeError(f"worker exit={code}")
                if homonym_cases or homonym_group:
                    worker_text = (out / "real-worker.log").read_text()
                    groups = [(int(count), outcome) for count, outcome in re.findall(
                        r"LE adapter: homonym entries=(\d+) outcome=(retained|suppressed)", worker_text)]
                    print(f"REAL homonym notification entry counts/outcomes={groups}")
                    if not groups or max(count for count, _ in groups) < 10:
                        raise RuntimeError("no 10-or-more-entry homonym notification observed")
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
