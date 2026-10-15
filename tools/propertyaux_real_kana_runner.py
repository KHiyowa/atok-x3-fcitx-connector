#!/usr/bin/env python3
"""Trusted Docker controller for the real-LE GTK2 shim kana integration test."""
import os
import pathlib
import subprocess
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
external = pathlib.Path(os.environ["ATOK_EXTERNAL_DIR"]).resolve()
runtime = pathlib.Path(os.environ["ATOK_RUNTIME_DIR"]).resolve()
stage = pathlib.Path(os.environ["ATOK_PROPERTYAUX_STAGE"]).resolve()
logs = pathlib.Path(os.environ["ATOK_PROPERTYAUX_LOG_DIR"])
image = os.environ.get("ATOK_TEST_IMAGE", "atok-x3-test:bookworm")
worker = pathlib.Path(os.environ.get("ATOK_PROPERTYAUX_WORKER", str(stage.parent / "worker/atok-worker"))).resolve()
if os.getuid() != 1000:
    raise SystemExit("Existing isolated fixtures require UID 1000")
for candidate in (runtime,):
    if candidate == ROOT or ROOT in candidate.parents or candidate in (external / "root", external / "update"):
        raise SystemExit(f"Unsafe runtime path: {candidate}")
if not worker.is_file():
    raise SystemExit(f"Missing built worker: {worker}")
logs.mkdir(parents=True, exist_ok=True)
pathlib.Path("/tmp/opencode").mkdir(mode=0o700, parents=True, exist_ok=True)

with tempfile.TemporaryDirectory(prefix="paux-real-kana-", dir="/tmp/opencode") as private:
    os.chmod(private, 0o700)
    socket_path = pathlib.Path(private) / "worker.sock"
    shared = ["--mount", f"type=bind,source={private},target=/ipc"]
    common = ["docker", "run", "--rm", "--init", "--pull=never", "--network=none",
              "--read-only", "--cap-drop=ALL", "--security-opt=no-new-privileges",
              "--pids-limit=32", "--memory=256m", "--user=1000:1000",
              "--ulimit=core=0", "--ulimit=cpu=30", "--tmpfs=/tmp:rw,nosuid,nodev,size=16m,uid=1000,gid=1000",
              "--env=HOME=/tmp", *shared,
              "--mount", f"type=bind,source={ROOT},target=/work,readonly",
              "--mount", f"type=bind,source={external / 'root'},target=/product,readonly",
              "--mount", f"type=bind,source={external / 'root/opt/atokx3'},target=/opt/atokx3,readonly",
              "--mount", f"type=bind,source={runtime},target=/opt/atokx3/lib/server,readonly",
              "--mount", f"type=bind,source={external / 'root/etc/opt/atokx3'},target=/etc/opt/atokx3,readonly",
              "--mount", f"type=bind,source={ROOT / 'tools/probe/passwd'},target=/etc/passwd,readonly",
              "--mount", f"type=bind,source={stage},target=/test,readonly"]
    worker_cmd = common + ["--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700",
        "--env=ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1", "--env=ATOK_IPC_DIAG=1", "--entrypoint=/lib32/ld-linux.so.2", image,
        "--library-path", "/lib32:/usr/lib32:/opt/atokx3/lib/server", "/work/" + str(worker.relative_to(ROOT)),
        "/product/usr/lib/iiim/le/atokx3/atokx3.so", "/ipc/worker.sock"]
    client_cmd = common + ["--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=1m,uid=1000,gid=1000",
        "--env=ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1", "--env=PAUX_WORKER_SOCKET=/ipc/worker.sock",
        "--env=ATOK_IPC_DIAG=1",
        "--workdir=/test", "--entrypoint=/test/propertyaux-launcher", image,
        "/test/test_shim_real_kana"]
    if os.environ.get("ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY") == "1":
        client_cmd.insert(client_cmd.index("--workdir=/test"), "--env=ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY=1")
    worker_log = (logs / "worker.log").open("w")
    client_log = (logs / "shim.log").open("w")
    proc = subprocess.Popen(worker_cmd, stdout=worker_log, stderr=subprocess.STDOUT)
    try:
        deadline = time.monotonic() + 20
        while not socket_path.exists():
            if proc.poll() is not None or time.monotonic() >= deadline:
                raise RuntimeError(f"fresh worker failed to create socket; see {logs / 'worker.log'}")
            time.sleep(0.02)
        client = subprocess.run(client_cmd, stdout=client_log, stderr=subprocess.STDOUT, timeout=30)
        client_log.flush()
        if client.returncode:
            raise RuntimeError(f"real shim test failed ({client.returncode}); see {logs / 'shim.log'} and {logs / 'worker.log'}")
        code = proc.wait(timeout=20)
        if code != 0:
            raise RuntimeError(f"worker exited {code}, expected normal EOF exit 0; see {logs / 'worker.log'}")
    finally:
        if proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
        worker_log.close()
        client_log.close()
    print(f"PASS real GTK2 shim kana integration; worker normal EOF exit 0; logs: {logs}")
