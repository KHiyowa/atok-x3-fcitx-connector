#!/usr/bin/env python3
"""64bit Python client -> Unix socket -> isolated real 32bit LE worker."""
import contextlib
import os
import pathlib
import socket
import struct
import subprocess
import sys
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools/probe"))
from external_paths import assets, runtime, test_image, test_library_mounts
from ipc_client import Client, integers, CREATE, FOCUS, KEY, LOOKUP, DESTROY, STATE, STOP, COMMIT, FORWARD, VERSION

AUX_GET = 8

def aux_request(values, strings=()):
    payload = struct.pack(">III", 4, len(values), len(strings))
    payload += b"".join(struct.pack(">I", value) for value in values)
    for text in strings:
        encoded = text.encode("utf-16-be")
        payload += struct.pack(">I", len(encoded) // 2) + encoded
    return payload

lines = []


def passed(message):
    lines.append("PASS " + message)
    print(lines[-1])


@contextlib.contextmanager
def worker(label, expected_exit=0, store=None, allow_kana_save=False, worker_binary=None, allow_native_save=False,
           allow_dicut_initial_view=False, native_gui=False, native_store=False, native_dicut=False):
    if os.getuid() != 1000:
        raise RuntimeError("Current isolated test setup requires host UID 1000")
    external = assets()
    binary = pathlib.Path(worker_binary) if worker_binary else ROOT / 'build/worker/atok-worker'
    binary_path = '/work/' + str(binary.resolve().relative_to(ROOT.resolve()))
    out = ROOT / "build/ipc"
    out.mkdir(parents=True, exist_ok=True)
    pathlib.Path("/tmp/opencode").mkdir(parents=True, exist_ok=True)
    if (native_gui or native_store or native_dicut) and store is None:
        raise RuntimeError("native store mode requires an explicit store directory")
    with tempfile.TemporaryDirectory(prefix="atok-ipc-", dir="/tmp/opencode") as tmp:
        path = pathlib.Path(tmp) / "worker.sock"
        command = [
            "docker", "run", "--rm", "--init", "--pull=never", "--network=none", "--read-only",
            "--cap-drop=ALL", "--security-opt=no-new-privileges", "--pids-limit=32",
            "--memory=256m", "--user=1000:1000", "--ulimit=core=0", "--ulimit=cpu=30",
            "--tmpfs=/tmp:rw,nosuid,nodev,size=16m", "--env=HOME=/tmp",
        ]
        if os.environ.get("ATOK_IPC_DIAG") == "1":
            command += ["--env=ATOK_IPC_DIAG=1"]
        if allow_kana_save:
            command += ["--env=ATOK_PROPERTYAUX_ALLOW_KANA_SAVE=1"]
        if allow_native_save:
            command += ["--env=ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1"]
        if allow_dicut_initial_view:
            command += ["--env=ATOK_DICUT_ALLOW_INITIAL_VIEW=1"]
        native_args = []
        if store is None:
            command += ["--tmpfs=/var/lib/iiim/le/atokx3:rw,nosuid,nodev,size=32m,uid=1000,gid=1000,mode=0700"]
        else:
            from external_paths import outside
            store = outside(store)
            store.mkdir(parents=True, exist_ok=True)
            if native_gui or native_store or native_dicut:
                command += ["--mount", f"type=bind,source={store},target=/native-store"]
                native_args = ["--native-store", "/native-store"]
                if native_gui:
                    native_args += ["--native-gui"]
                if native_dicut:
                    native_args += ["--native-dicut"]
            else:
                command += ["--mount", f"type=bind,source={store},target=/var/lib/iiim/le/atokx3"]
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
                    binary_path,
                     "/product/usr/lib/iiim/le/atokx3/atokx3.so", "/ipc/worker.sock"] + native_args
        with (out / f"{label}.log").open("w") as log:
            process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
            try:
                deadline = time.monotonic() + 15
                while not path.exists():
                    if process.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError(f"worker did not start; see build/ipc/{label}.log")
                    time.sleep(0.02)
                yield path
                code = process.wait(timeout=20)
                if code != expected_exit:
                    raise AssertionError((label, code, expected_exit))
                lines.append(f"WORKER {label} exit_status={code} expected={expected_exit}")
            finally:
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait(timeout=10)


def convert(c, sid, word):
    c.type(sid, word)
    c.key(sid, 32, 32)
    c.key(sid, 32, 32)


def commit_text(events):
    return [(sid, value) for kind, sid, value in events if kind == COMMIT]


def normal():
    with worker("normal") as path, (ROOT / "build/ipc/normal-transcript.log").open("w", encoding="utf-8") as trace:
        c = Client(path, transcript=trace)
        try:
            c.request(CREATE, 11, fragmented=True)
            c.request(CREATE, 22)
            help_reply = c.request(AUX_GET, 22, aux_request(
                [0, 0, 0xff200001, 0, 0], ["日本", "", "😀"]))
            assert any(event[0] == 106 and event[1] == 22 for event in help_reply), help_reply
            passed("HelpInfo AUX8 accepts observed 5-integer / 3-string UTF-16 payload")
            c.request(AUX_GET, 22, aux_request([1, 0, 0xff200004]), expected_error=1)
            c.request(AUX_GET, 22, aux_request([7, 0, 0xff200004]), expected_error=1)
            c.request(AUX_GET, 22, aux_request([7, 0, 0xff200002]), expected_error=1)
            c.request(AUX_GET, 22, aux_request([5, 0, 0x04200004]), expected_error=1)
            c.request(AUX_GET, 22, struct.pack(">III", 3, 0, 0), expected_error=1)
            c.request(CREATE, 11, expected_error=2)
            c.request(STATE, 99, expected_error=2)
            c.request(FOCUS, 11, b"", expected_error=1)
            c.request(KEY, 11, integers(65, 97, 0), expected_error=3)
            c.request(FOCUS, 11, integers(1))
            c.request(LOOKUP, 11, integers(1, 1), expected_error=3)
            c.request(KEY, 11, integers(65, 0xD800, 0), expected_error=1)
            c.request(KEY, 11, integers(65, 0x10000, 0), expected_error=1)
            c.request(LOOKUP, 11, integers(3, 0), expected_error=3)
            c.request(999, 11, expected_error=1)
            passed("fragmented frame, duplicate/unknown session, invalid payload/key/action guards")
            convert(c, 11, "kanji")
            a = c.states[11]
            assert a["visible"] and a["candidates"][2] == "幹事", a
            assert not c.request(LOOKUP, 11, integers(2, 3))
            c.request(FOCUS, 22, integers(1))
            assert not c.states[11]["visible"] and c.states[11]["preedit"] == "幹事"
            convert(c, 22, "hashi")
            c.request(LOOKUP, 22, integers(2, 3))
            assert c.states[22]["preedit"] == "箸"
            c.request(FOCUS, 11, integers(1))
            assert c.states[11]["visible"] and c.states[11]["preedit"] == "幹事"
            assert c.states[22]["preedit"] == "箸" and not c.states[22]["visible"]
            assert commit_text(c.key(11, 10, 10)) == [(11, "幹事")]
            c.request(FOCUS, 22, integers(1))
            assert c.states[22]["visible"] and c.states[22]["preedit"] == "箸"
            assert commit_text(c.key(22, 10, 10)) == [(22, "箸")]
            passed("two-session retained preedit/lookup and correctly routed commits: A=幹事 B=箸")
            convert(c, 22, "kanji")
            c.request(LOOKUP, 22, integers(6, 0))
            state = c.states[22]
            assert state["page_start"] == 9 and state["visible"], state
            expected = state["candidates"][0]
            assert commit_text(c.request(LOOKUP, 22, integers(1, 10))) == [(22, expected)]
            passed("AUX next-page and ordinal10 commit equals current core candidate")
            convert(c, 22, "hashi")
            c.key(22, 27, 27)
            assert not c.states[22]["visible"] and not c.states[22]["preedit"]
            c.request(LOOKUP, 22, integers(1, 3), expected_error=3)
            events = c.key(22, 10, 10)
            assert not commit_text(events) and any(e[0] == FORWARD for e in events)
            passed("Esc invalidates selection; Enter forwarded rather than fabricated commit")
            convert(c, 22, "nihongo")
            assert c.states[22]["page_count"] and not c.states[22]["visible"], c.states[22]
            c.request(LOOKUP, 22, integers(1, 1), expected_error=3)
            assert commit_text(c.key(22, 10, 10)) == [(22, "にほんご")]
            passed("nihongo cached-but-hidden page refuses forced selection")
            for i in range(20):
                word = "kanji" if i % 2 == 0 else "hashi"
                convert(c, 22, word)
                expected = c.states[22]["candidates"][2]
                assert commit_text(c.request(LOOKUP, 22, integers(1, 3))) == [(22, expected)]
            passed("20/20 learning-aware commits match current IPC candidates")
            c.request(DESTROY, 11)
            c.request(STATE, 11, expected_error=2)
            c.request(CREATE, 11)
            assert not c.states[11]["preedit"] and not c.states[11]["visible"]
            c.request(DESTROY, 11)
            c.request(DESTROY, 22)
            for sid in range(100, 116):
                c.request(CREATE, sid)
            c.request(CREATE, 116, expected_error=4)
            for sid in range(100, 116):
                c.request(DESTROY, sid)
            passed("16-session limit enforced; slots released after destruction")
            c.request(STOP)
            passed("session destruction/recreation does not reuse stale adapter state")
        finally:
            c.close()


def idle_lifecycle():
    # The real worker must survive silence between complete frames. It may not
    # treat the socket receive timeout as a reason to exit while no frame is in
    # progress, including after a context is destroyed.
    with worker("idle-lifecycle") as path:
        c = Client(path)
        try:
            c.request(CREATE, 1)
            c.request(FOCUS, 1, integers(1))
            time.sleep(11)
            c.request(STATE, 1)
            passed("real LE idle 11s between complete frames keeps the worker alive")
            c.request(DESTROY, 1)
            time.sleep(11)
            c.request(CREATE, 1)
            c.request(FOCUS, 1, integers(1))
            c.type(1, "a")
            assert c.states[1]["preedit"] == "あ", c.states[1]
            c.key(1, 32, 32)
            passed("real LE CREATE after DESTROY + idle 11s accepts input")
            c.request(DESTROY, 1)
            c.request(STOP)
        finally:
            c.close()


def malformed():
    for label, data in [
        ("oversize", integers(1048577, VERSION, STATE, 1, 1)),
        ("short-frame", integers(15, VERSION, STATE, 1, 1)),
        ("wrong-version", integers(16, VERSION+1, STATE, 1, 1)),
        ("partial-header", b"\0\0"),
        ("partial-payload", integers(20, VERSION, FOCUS, 1, 1) + b"\0"),
    ]:
        with worker(label, expected_exit=10) as path:
            with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as sock:
                sock.settimeout(15)
                sock.connect(str(path))
                sock.sendall(data)
                sock.shutdown(socket.SHUT_WR)
                assert sock.recv(1) == b""
        passed(f"malformed frame disconnected: {label}")


if __name__ == "__main__":
    assert struct.calcsize("P") == 8, "test client should be 64bit"
    try:
        normal()
        idle_lifecycle()
        malformed()
    finally:
        out = ROOT / "build/ipc"
        out.mkdir(parents=True, exist_ok=True)
        (out / "results.log").write_text("\n".join(lines) + "\n", encoding="utf-8")
