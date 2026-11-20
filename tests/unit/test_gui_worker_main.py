import importlib.util
import os
from pathlib import Path
import signal
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import shutil


ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "gui_worker_main_under_test", ROOT / "tools/gui/worker.py")
worker = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(worker)


class FakeProcess:
    def __init__(self, command, **kwargs):
        self.command = command
        self.returncode = None
        socket_path = Path(command[-1])
        socket_path.write_text("ready fixture")

    def poll(self):
        return self.returncode

    def wait(self, timeout=None):
        self.returncode = 0
        return 0

    def terminate(self):
        self.returncode = -15


class WorkerMainValidationTests(unittest.TestCase):
    def setUp(self):
        self.assertEqual(os.getuid(), 1000, "worker controller contract requires UID 1000")
        self.opencode = Path("/tmp/opencode")
        self.opencode.mkdir(mode=0o700, parents=True, exist_ok=True)
        self.sessions = []
        self.auxiliary = []

    def session(self, name=None, ipc="directory"):
        name = name or "atok-gui-" + os.urandom(4).hex()
        path = self.opencode / name
        path.mkdir(mode=0o700)
        self.sessions.append(path)
        if ipc == "symlink":
            outside = Path(tempfile.mkdtemp())
            self.auxiliary.append(outside)
            (path / "ipc").symlink_to(outside, target_is_directory=True)
        else:
            (path / "ipc").mkdir(mode=0o700)
            if ipc == "open":
                (path / "ipc").chmod(0o755)
        return path

    def tearDown(self):
        for path in self.sessions:
            shutil.rmtree(path, ignore_errors=True)
        for path in self.auxiliary:
            shutil.rmtree(path, ignore_errors=True)

    def invoke(self, session, seconds="1", name=None):
        argv = [str(session), "--seconds", str(seconds)]
        env = patch.dict(os.environ, {"ATOK_GUI_WORKER_CONTAINER_NAME": name or ""})
        with env, patch("sys.argv", ["worker.py", *argv]):
            worker.main()

    def test_rejects_bad_session_parent_name_and_ipc(self):
        invalid = Path(tempfile.mkdtemp())
        (invalid / "ipc").mkdir()
        for session, message in (
            (invalid, "Expected private prepared GUI trial directory"),
            (self.session("atok-gui-short"), "Expected private prepared GUI trial directory"),
            (self.session(ipc="symlink"), "Expected private IPC subdirectory"),
            (self.session(ipc="open"), "Expected private IPC subdirectory"),
        ):
            with self.subTest(message=message), patch.object(worker, "command") as command:
                with self.assertRaisesRegex(RuntimeError, message):
                    self.invoke(session)
                command.assert_not_called()
        shutil.rmtree(invalid, ignore_errors=True)

    def test_rejects_invalid_duration_and_container_nonce(self):
        session = self.session()
        with patch.object(worker, "command") as command:
            with self.assertRaisesRegex(RuntimeError, "Requires UID 1000"):
                self.invoke(session, seconds=1801)
            command.assert_not_called()
        session = self.session()
        with patch.object(worker, "command") as command:
            with self.assertRaisesRegex(RuntimeError, "Unsafe session worker container name"):
                self.invoke(session, name="atok-gui-worker-short")
            command.assert_not_called()

    def test_worker_cleanup_failure_is_reported_not_success(self):
        session = self.session()
        name = "atok-gui-worker-0123456789abcdef"
        docker = ["docker"]

        def fake_run(args, **kwargs):
            if args[:2] == docker + ["stop"]:
                return subprocess.CompletedProcess(args, 1)
            if args[:2] == docker + ["ps"]:
                return subprocess.CompletedProcess(args, 0, name + "\n", "")
            if args[:2] == docker + ["inspect"]:
                return subprocess.CompletedProcess(args, 0, "running\n", "")
            self.fail(f"unexpected Docker command: {args}")

        with patch.object(worker, "command", return_value=["fake", str(session / "ipc/worker.sock")]), \
                patch.object(worker.subprocess, "Popen", FakeProcess), \
                patch.object(worker.subprocess, "run", side_effect=fake_run), \
                patch.object(worker.time, "sleep", return_value=None), \
                patch.object(worker.signal, "signal",
                             side_effect=lambda sig, handler: handler(sig, None)
                             if sig == signal.SIGTERM else None):
            with self.assertRaisesRegex(RuntimeError, "Worker container cleanup is unverified"):
                self.invoke(session, name=name)

    def test_created_container_is_removed_by_exact_name(self):
        name = "atok-gui-worker-0123456789abcdef"
        calls = []

        def fake_run(args, **kwargs):
            calls.append(args)
            if args[:2] == ["docker", "stop"]:
                return subprocess.CompletedProcess(args, 1)
            if args[:2] == ["docker", "ps"]:
                present = not any(call[:2] == ["docker", "rm"] for call in calls)
                return subprocess.CompletedProcess(args, 0, name + "\n" if present else "", "")
            if args[:2] == ["docker", "inspect"]:
                return subprocess.CompletedProcess(args, 0, "created\n", "")
            if args[:2] == ["docker", "rm"]:
                self.assertEqual(args, ["docker", "rm", name])
                return subprocess.CompletedProcess(args, 0)
            self.fail(f"unexpected Docker command: {args}")

        process = type("ExitedProcess", (), {
            "wait": lambda self, timeout=None: 0,
            "poll": lambda self: 0,
        })()
        with patch.object(worker.subprocess, "run", side_effect=fake_run):
            worker.stop_and_verify_worker(name, process)
        self.assertIn(["docker", "rm", name], calls)
        self.assertFalse(any("prune" in call for call in calls))


if __name__ == "__main__":
    unittest.main()
