import os
import pathlib
import select
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import unittest


ROOT = pathlib.Path(__file__).resolve().parents[2]
SCRIPT = ROOT / "tools/gui/start-desktop-private-trial.sh"
EXPECTED_ADDON = "c8884cdaaaeff3aaf1a99dd0c5c1492e5b641df2455106c85c0e2ae68c8968aa"
EXPECTED_WORKER = "ce6e97a256cf405ddd265ddb271e342b1555237cb5c5be91da54017a65672b11"
EXPECTED_VIEWER = "da46500b750b563ab9361f3ea57252baabc663b74d30034c373f847fe96b8c8d"


class DesktopPrivateTrialTests(unittest.TestCase):
    def setUp(self):
        if os.getuid() != 1000 or os.getgid() != 1000:
            self.skipTest("existing GUI worker controller requires UID/GID 1000")
        self.tmp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.tmp.name)
        self.bin = self.root / "bin"
        self.bin.mkdir()
        self.artifacts = self.root / "artifacts"
        self.artifacts.mkdir()
        (self.artifacts / "atokx3.so").write_bytes(b"fake addon fixture\n")
        (self.artifacts / "atok-worker").write_bytes(b"fake worker fixture\n")
        (self.artifacts / "atok-detail-viewer").write_bytes(b"fake viewer fixture\n")
        (self.artifacts / "build64").mkdir()
        (self.artifacts / "build64/CMakeCache.txt").write_text(
            "ATOK_TEST_SCHEMA2_SPAN_OPT_IN:BOOL=ON\n"
        )
        (self.artifacts / "worker32").mkdir()
        (self.artifacts / "worker32/atok-worker").write_bytes(b"fake worker fixture\n")

        self.calls = self.root / "calls"
        self.events = self.root / "events"
        self.owner_checks = self.root / "owner-checks"
        self.state = self.root / "fake-docker"
        self.state.mkdir()
        self.running = self.root / "existing-fcitx"
        self.bus_owner = self.root / "existing-bus-owner"
        self.bus_error = self.root / "bus-error"
        self.fcitx_pid = self.root / "trial-fcitx.pid"
        self.fcitx_started = self.root / "trial-fcitx-started"
        self.fcitx_env = self.root / "trial-fcitx-env"
        self._install_pgrep()
        self._install_busctl()
        self._install_docker()
        self._install_fcitx()
        self._install_stat()
        self._install_ps()
        self._install_sha256sum()
        self.env = dict(os.environ)
        self.env.pop("XAUTHORITY", None)
        self.env.update({
            "PATH": f"{self.bin}:/usr/bin:/bin",
            "ATOK_GUI_TRIAL_ARTIFACTS": str(self.artifacts),
            "ATOK_EXTERNAL_DIR": str(self.root),
            "ATOK_RUNTIME_DIR": str(self.root),
            "HOME": str(self.root / "host-home"),
            "XDG_CONFIG_HOME": str(self.root / "host-config"),
            "XDG_DATA_HOME": str(self.root / "host-data"),
            "XDG_RUNTIME_DIR": str(self.root / "host-runtime"),
            "WAYLAND_DISPLAY": "wayland-test",
            "DISPLAY": ":fake0",
            "DBUS_SESSION_BUS_ADDRESS": "unix:path=/fake/session-bus",
            "QT_PLUGIN_PATH": "/host/qt/plugins",
            "PYTHONPATH": "/host/python/modules",
            "ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE": "1",
            "ATOK_DICUT_ALLOW_INITIAL_VIEW": "1",
        })

    def tearDown(self):
        self.tmp.cleanup()

    def _write_executable(self, name, text):
        path = self.bin / name
        path.write_text("#!/bin/bash\nset -eu\n" + text)
        path.chmod(0o755)
        return path

    def _install_stat(self):
        self._write_executable("stat", """
if [ "$#" -ge 3 ] && [ "$1" = -c ] && [ "$3" = /var/run/docker.sock ]; then
    echo 975
    exit 0
fi
exec /usr/bin/stat "$@"
""")

    def _install_ps(self):
        self._write_executable("ps", """
pid=${!#}
state=$(awk '{print $3}' "/proc/$pid/stat" 2>/dev/null || :)
if [ -z "$state" ]; then
    exit 1
fi
echo "$state"
""")

    def _install_sha256sum(self):
        path = self.bin / "sha256sum"
        path.write_text(f"""#!{sys.executable}
import hashlib
import pathlib
import sys

expected = {{
    "atokx3.so": ("fake addon fixture\\n".encode(), "{EXPECTED_ADDON}"),
    "atok-worker": ("fake worker fixture\\n".encode(), "{EXPECTED_WORKER}"),
    "atok-detail-viewer": ("fake viewer fixture\\n".encode(), "{EXPECTED_VIEWER}"),
}}
for value in sys.argv[1:]:
    item = pathlib.Path(value)
    content = item.read_bytes()
    pinned = expected.get(item.name)
    digest = pinned[1] if pinned and content == pinned[0] else hashlib.sha256(content).hexdigest()
    print(f"{{digest}}  {{value}}")
""")
        path.chmod(0o755)

    def _install_pgrep(self):
        running = shlex.quote(str(self.running))
        pidfile = shlex.quote(str(self.fcitx_pid))
        self._write_executable("pgrep", f"""
if [ -e {running} ]; then echo 4321; exit 0; fi
if [ -f {pidfile} ]; then
    pid=$(cat {pidfile})
    state=$(awk '{{print $3}}' "/proc/$pid/stat" 2>/dev/null || :)
    if [ -n "$state" ] && [ "$state" != Z ] && kill -0 "$pid" 2>/dev/null; then echo "$pid"; exit 0; fi
fi
exit 1
""")

    def _install_busctl(self):
        owner = shlex.quote(str(self.bus_owner))
        pidfile = shlex.quote(str(self.fcitx_pid))
        owner_checks = shlex.quote(str(self.owner_checks))
        self._write_executable("busctl", f"""
case "$*" in
    *" list")
        if [ -e {owner} ]; then
            printf 'org.fcitx.Fcitx5 4321 fake 1000 :1.55 - -\\n'
        elif [ -f {pidfile} ]; then
            pid=$(cat {pidfile})
            printf 'org.fcitx.Fcitx5 %s fake 1000 :1.56 - -\\n' "$pid"
        else
            printf 'org.fcitx.Fcitx5 - - - (activatable) - - -\\n'
        fi ;;
    *" NameHasOwner "*)
        printf x >> {owner_checks}
        [ ! -e {shlex.quote(str(self.bus_error))} ] || exit 2
        if [ -e {owner} ]; then echo 'b true'
        elif [ -f {pidfile} ]; then
            pid=$(cat {pidfile}); state=$(awk '{{print $3}}' "/proc/$pid/stat" 2>/dev/null || :)
            if [ -n "$state" ] && [ "$state" != Z ] && kill -0 "$pid" 2>/dev/null; then echo 'b true'; else echo 'b false'; fi
        else echo 'b false'; fi ;;
    *GetNameOwner*) printf x >> {owner_checks}; if [ -e {owner} ]; then echo 's ":1.55"'; elif [ -f {pidfile} ]; then echo 's ":1.56"'; else exit 1; fi ;;
    *GetConnectionUnixProcessID*) if [ -e {owner} ]; then echo 'u 4321'; elif [ -f {pidfile} ]; then printf 'u %s\\n' "$(cat {pidfile})"; else exit 1; fi ;;
    *) exit 2 ;;
esac
""")

    def _wait_for_owner_checks(self, count, timeout=8):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if self.owner_checks.exists() and len(self.owner_checks.read_text()) >= count:
                return
            time.sleep(0.02)
        self.fail(f"runner made fewer than {count} bus-owner checks")

    def _wait_for_marker(self, marker, timeout=8):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if marker.exists():
                return
            time.sleep(0.02)
        self.fail(f"fake process did not reach synchronization marker {marker}")

    def _wait_for_ready(self, proc, timeout=8):
        proc._trial_stdout_prefix = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if proc.stdout in select.select([proc.stdout], [], [], 0.05)[0]:
                line = proc.stdout.readline()
                proc._trial_stdout_prefix.append(line)
                if "process, D-Bus owner PID, mapped addon path and file hash verified" in line:
                    return
            if proc.poll() is not None:
                break
        self.fail("runner did not reach its verified-ready announcement")

    @staticmethod
    def _communicate(proc, timeout=8):
        stdout, stderr = proc.communicate(timeout=timeout)
        prefix = "".join(getattr(proc, "_trial_stdout_prefix", []))
        if proc.stdout:
            proc.stdout.close()
        if proc.stderr:
            proc.stderr.close()
        return prefix + stdout, stderr

    @staticmethod
    def _stop_test_process(proc):
        if proc.poll() is None:
            proc.send_signal(2)
            try:
                proc.communicate(timeout=12)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.communicate()
        if proc.stdout:
            proc.stdout.close()
        if proc.stderr:
            proc.stderr.close()

    def _fail_before_fcitx_start(self, proc):
        if proc.poll() is None:
            proc.send_signal(2)
        try:
            stdout, stderr = self._communicate(proc, timeout=35)
        except subprocess.TimeoutExpired:
            proc.kill()
            stdout, stderr = self._communicate(proc, timeout=5)
            logs = []
            for session in pathlib.Path("/tmp/opencode").glob("atok-gui-*"):
                log = session / "logs/worker-controller.log"
                if log.is_file():
                    logs.append(f"{log}:\n{log.read_text(errors='replace')}")
            state = sorted(p.name for p in self.state.iterdir())
            calls = self.calls.read_text(errors="replace") if self.calls.exists() else "<none>"
            stderr += "\n" + "\n".join(logs)
            stderr += f"\nFAKE_STATE={state}\nFAKE_CALLS=\n{calls}"
        self.fail(f"fake Fcitx did not start (rc={proc.returncode}): {stdout}\n{stderr}")

    def _install_docker(self, mode="normal"):
        state = shlex.quote(str(self.state))
        calls = shlex.quote(str(self.calls))
        events = shlex.quote(str(self.events))
        cleanup_trigger = shlex.quote(str(self.state / "cleanup-trigger"))
        mode = shlex.quote(mode)
        script = f"""
mode={mode}
if [ "${{1:-}}" = ps ]; then
    [ "$mode" != query-failure-on-cleanup ] || [ ! -e {cleanup_trigger} ] || exit 44
    for f in {state}/controller.* {state}/worker.*; do
        [ -f "$f" ] || continue
        case "$f" in *.pid) continue ;; esac
        basename "$f" | sed 's/^[^.]*\\.//'
    done
    exit 0
fi
if [ "${{1:-}}" = inspect ]; then
    [ "$mode" != query-failure-on-cleanup ] || [ ! -e {cleanup_trigger} ] || exit 44
    name=${{!#}}
    [ -f {state}/controller."$name" ] || [ -f {state}/worker."$name" ] || exit 1
    if [ -f {state}/created."$name" ]; then echo created; else echo running; fi
    exit 0
fi
if [ "${{1:-}}" = rm ]; then
    name=${{!#}}
    printf 'rm %s\\n' "$name" >> {calls}
    case "$name" in atok-gui-controller-*|atok-gui-worker-*) ;; *) exit 46 ;; esac
    rm -f {state}/controller."$name" {state}/worker."$name" {state}/created."$name"
    exit 0
fi
if [ "${{1:-}}" = stop ] || [ "${{1:-}}" = kill ]; then
    action=$1
    name=${{!#}}
    printf '%s %s\\n' "$action" "$name" >> {calls}
    printf 'docker-%s %s\\n' "$action" "$name" >> {events}
    if [ "$mode" = second-signal-delay ] && [ "$action" = stop ] && [[ "$name" = atok-gui-worker-* ]]; then
        touch {state}/stop-delay
        sleep 1
    fi
    if [ "$mode" = delayed-create ] && [ "$action" = stop ] &&
       [[ "$name" = atok-gui-worker-* ]] && [ ! -e {state}/worker-stop-first ]; then
        rm -f {state}/worker."$name"
        touch {state}/worker-stop-first
        while [ ! -e {state}/allow-delayed-create ]; do sleep 0.01; done
        : > {state}/worker."$name"
        touch {state}/delayed-create-complete
        exit 0
    fi
    if [ "$mode" = stop-failure ] && [ "$action" = stop ] && [[ "$name" = atok-gui-worker-* ]]; then
        exit 23
    fi
    if [ "$mode" = controller-stop-failure ] && [ "$action" = stop ] && [[ "$name" = atok-gui-controller-* ]]; then
        exit 25
    fi
    if [[ "$name" = atok-gui-controller-* ]]; then
        rm -f {state}/controller."$name"
        [ ! -f {state}/controller.pid ] || kill -TERM "$(cat {state}/controller.pid)" 2>/dev/null || :
    elif [[ "$name" = atok-gui-worker-* ]]; then
        rm -f {state}/worker."$name"
    fi
    exit 0
fi
if [ "${{1:-}}" = run ]; then
    printf 'run %s\\n' "$*" >> {calls}
    [ "$mode" != run-failure ] || exit 42
    controller=
    worker=
    for arg in "$@"; do
        case "$arg" in
            --name=atok-gui-controller-*) controller=${{arg#--name=}} ;;
            --env=ATOK_GUI_WORKER_CONTAINER_NAME=*) worker=${{arg#*ATOK_GUI_WORKER_CONTAINER_NAME=}} ;;
        esac
    done
    session=${{!#}}
    [ -n "$controller" ] && [ -n "$worker" ] || exit 43
    if [ "$mode" = bad-addon-hash ]; then
        chmod 600 "$session/addon/atokx3.so"
        printf 'tampered addon\\n' > "$session/addon/atokx3.so"
    fi
    : > {state}/controller."$controller"
    : > {state}/worker."$worker"
    if [ "$mode" = created-container ]; then
        : > {state}/created."$worker"
    fi
    echo $$ > {state}/controller.pid
    if [ "$mode" = worker-no-ready ] || [ "$mode" = created-container ]; then
        touch {state}/worker-no-ready
        exit 24
    fi
    {shlex.quote(sys.executable)} -c 'import socket,sys,time; s=socket.socket(socket.AF_UNIX); s.bind(sys.argv[1]); print(\"READY socket=\"+sys.argv[1], flush=True); time.sleep(120)' "$session/ipc/worker.sock" &
    socket_pid=$!
    cleanup_socket() {{
        kill "$socket_pid" 2>/dev/null || :
        wait "$socket_pid" 2>/dev/null || :
        rm -f {state}/controller."$controller"
        case "$mode" in
            normal|bad-addon-hash) rm -f {state}/worker."$worker" ;;
            delayed-create) ;;
        esac
    }}
    trap cleanup_socket EXIT
    trap 'exit 0' TERM INT
    if [ "$mode" = worker-exit-after-ready ]; then
        for _ in $(seq 1 100); do
            grep -Fq "READY socket=$session/ipc/worker.sock" "$session/logs/worker-controller.log" && break
            sleep 0.01
        done
        touch {state}/worker-exit-ready
        exit 23
    fi
    [ "$mode" != second-signal-delay ] || touch {state}/stop-delay
    while :; do sleep 0.1; done
fi
exit 45
"""
        self._write_executable("docker", script)

    def _install_fcitx(self, mode="normal", map_artifact=False):
        started = shlex.quote(str(self.fcitx_started))
        pidfile = shlex.quote(str(self.fcitx_pid))
        envfile = shlex.quote(str(self.fcitx_env))
        if map_artifact:
            map_expr = f"p={str(self.artifacts / 'atokx3.so')!r}"
        else:
            map_expr = 'p=os.environ["FCITX_ADDON_DIRS"].split(":")[0]+"/atokx3.so"'
        exit_code = "sys.exit(17)" if mode == "exit" else "time.sleep(120)"
        py = (
            "import ctypes,mmap,os,signal,sys,time; "
            "ctypes.CDLL(None).prctl(15,b'fcitx5',0,0,0); "
            f"{map_expr}; "
            "f=open(p,'rb'); m=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ); "
            f"open({str(self.fcitx_pid)!r},'w').write(str(os.getpid())); "
            f"open({str(self.fcitx_started)!r},'w').write('yes'); "
            "signal.signal(signal.SIGTERM,lambda *_:(open("
            f"{str(self.events)!r},'a').write('fcitx-stop\\n'),open({str(self.state / 'cleanup-trigger')!r},'w').write('yes'),sys.exit(0))); "
            f"{exit_code}"
        )
        pyq = shlex.quote(py)
        envq = shlex.quote(envfile)
        _ = mode
        self._write_executable("fcitx5", f"""
env > {envq}
exec {shlex.quote(sys.executable)} -c {pyq}
""")

    def _new_session_from_output(self, output):
        marker = "Private files retained for inspection: "
        self.assertIn(marker, output)
        session = pathlib.Path(output.split(marker)[-1].strip())
        self.assertEqual(session.parent, pathlib.Path("/tmp/opencode"))
        self.assertTrue(session.name.startswith("atok-gui-"))
        return session

    def test_live_process_or_bus_owner_refuses_before_docker(self):
        for marker in (self.running, self.bus_owner):
            marker.touch()
            result = subprocess.run(["sh", str(SCRIPT)], env=self.env,
                                    text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertFalse(self.calls.exists())
            self.assertFalse(self.fcitx_started.exists())
            if marker == self.bus_owner:
                self.assertIn("already has an Fcitx5 owner", result.stderr)
            marker.unlink()

    def test_bus_inspection_error_fails_closed(self):
        self.bus_error.touch()
        result = subprocess.run(["sh", str(SCRIPT)], env=self.env,
                                text=True, capture_output=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Cannot inspect the selected session bus", result.stderr)
        self.assertFalse(self.calls.exists())
        self.assertFalse(self.fcitx_started.exists())

    def test_private_env_verified_addon_bus_and_cleanup_order(self):
        self._install_docker("normal")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not self.fcitx_started.exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            if not self.fcitx_started.exists():
                self._fail_before_fcitx_start(proc)
            self._wait_for_ready(proc)
            proc.send_signal(2)
            stdout, stderr = self._communicate(proc)
            self.assertEqual(proc.returncode, 130, stderr)
            self.assertIn("Cleanup verified", stdout)
            session = self._new_session_from_output(stdout)
            env_text = self.fcitx_env.read_text()
            for expected in (
                f"HOME={session}/home",
                f"XDG_CONFIG_HOME={session}/config",
                f"XDG_DATA_HOME={session}/data",
                f"XDG_RUNTIME_DIR={session}/runtime",
                f"FCITX_CONFIG_HOME={session}/config",
                f"FCITX_DATA_HOME={session}/data",
                f"DBUS_SESSION_BUS_ADDRESS={self.env['DBUS_SESSION_BUS_ADDRESS']}",
                f"ATOK_FCITX_DETAIL_HELPER={session}/viewer/atok-detail-viewer",
                "ATOK_TEST_SCHEMA2_SPAN_OPT_IN=1",
            ):
                self.assertIn(expected, env_text)
            for denied in ("LD_PRELOAD=", "QT_PLUGIN_PATH=", "PYTHONPATH=",
                           "WAYLAND_DISPLAY=",
                           "ATOK_PROPERTYAUX_", "ATOK_DICUT_"):
                self.assertNotIn(denied, env_text)
            events = self.events.read_text().splitlines()
            self.assertLess(events.index("fcitx-stop"),
                            next(i for i, e in enumerate(events) if e.startswith("docker-stop atok-gui-controller-")))
            docker_run = next(line for line in self.calls.read_text().splitlines()
                              if line.startswith("run "))
            self.assertIn(f"--workdir {ROOT}", docker_run)
            self.assertIn(f"ATOK_WORKER_BUILD_DIR={self.artifacts}/worker32", docker_run)
            self.assertIn(f"ATOK_GUI_WORKER_CONTAINER_NAME=atok-gui-worker-", docker_run)
            self.assertIn("python3 tools/gui/worker.py", docker_run)
            self.assertNotIn("/tmp/tools/gui/worker.py", docker_run)
            self.assertFalse(any(p.name.startswith("worker.atok-gui-worker-")
                                 for p in self.state.iterdir()))
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_wrong_mapped_addon_path_fails_closed(self):
        self._install_docker("normal")
        self._install_fcitx(map_artifact=True)
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not self.fcitx_started.exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            if not self.fcitx_started.exists():
                self._fail_before_fcitx_start(proc)
            self._wait_for_owner_checks(2)
            self.assertIsNone(proc.poll(), "wrong path must not be accepted as ready")
            proc.send_signal(2)
            stdout, stderr = self._communicate(proc)
            self.assertEqual(proc.returncode, 130, stderr)
            self.assertNotIn("process, D-Bus owner PID, mapped addon path and file hash verified",
                             stdout)
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_worker_readiness_failure_fails_closed(self):
        self._install_docker("worker-no-ready")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.state / "worker-no-ready")
            stdout, stderr = self._communicate(proc, timeout=8)
            self.assertEqual(proc.returncode, 1, stderr)
            self.assertIn("Fresh Docker worker did not become ready", stderr)
            self.assertIn("Cleanup verified", stdout)
            self.assertFalse(self.fcitx_started.exists())
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_worker_exit_immediately_after_ready_fails_closed(self):
        self._install_docker("worker-exit-after-ready")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.state / "worker-exit-ready")
            stdout, stderr = self._communicate(proc, timeout=8)
            self.assertEqual(proc.returncode, 1, stderr)
            self.assertIn("Fresh Docker worker did not become ready", stderr)
            self.assertIn("Cleanup verified", stdout)
            self.assertFalse(self.fcitx_started.exists())
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_fcitx_immediate_exit_fails_closed(self):
        self._install_docker("normal")
        self._install_fcitx(mode="exit")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.fcitx_started)
            stdout, stderr = self._communicate(proc, timeout=8)
            self.assertEqual(proc.returncode, 1, stderr)
            self.assertIn("Fcitx did not become ready", stderr)
            self.assertIn("Cleanup verified", stdout)
            self.assertNotIn("process, D-Bus owner PID, mapped addon path and file hash verified",
                             stdout)
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_signal_during_fcitx_fork_window_stops_only_trial_child(self):
        marker = shlex.quote(str(self.state / "env-forked"))
        self._write_executable("env", f"""
if [ "$#" -gt 0 ]; then
    printf '%s\\n' "$$" > {marker}
    kill -TERM "$PPID"
fi
exec /usr/bin/env "$@"
""")
        self._install_docker("normal")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.state / "env-forked")
            stdout, stderr = self._communicate(proc, timeout=10)
            self.assertEqual(proc.returncode, 143, stderr)
            self.assertIn("Cleanup verified", stdout)
            trial_pid = int((self.state / "env-forked").read_text())
            self.assertFalse(pathlib.Path(f"/proc/{trial_pid}").exists())
            self.assertFalse(self.running.exists(), "must not signal another process")
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_signal_during_worker_controller_fork_window_reaps_child(self):
        marker = shlex.quote(str(self.state / "worker-forked"))
        args_marker = shlex.quote(str(self.state / "env-args"))
        helper = shlex.quote(str(ROOT / "tools/gui/worker.sh"))
        self._write_executable("env", f"""
printf '%s\\n' "$@" >> {args_marker}
found_helper=0
for arg do [ "$arg" = {helper} ] && found_helper=1; done
if [ "$found_helper" = 1 ]; then
    printf '%s\\n' "$$" > {marker}
    kill -TERM "$PPID"
fi
exec /usr/bin/env "$@"
""")
        self._install_docker("normal")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not (self.state / "worker-forked").exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.02)
            if not (self.state / "worker-forked").exists():
                proc.kill()
                stdout, stderr = self._communicate(proc, timeout=5)
                args = ((self.state / "sh-args").read_text()
                        if (self.state / "sh-args").exists() else "<no fake sh calls>")
                self.fail(f"worker helper fork hook was not reached rc={proc.returncode}: "
                          f"{stdout}\\n{stderr}\\nFAKE_SH_ARGS={args}")
            controller_child = int((self.state / "worker-forked").read_text())
            stdout, stderr = self._communicate(proc, timeout=12)
            self.assertEqual(proc.returncode, 143, stderr)
            self.assertIn("Cleanup verified", stdout)
            self.assertFalse(pathlib.Path(f"/proc/{controller_child}").exists(),
                             "the forked controller client must be reaped")
            self.assertFalse(self.fcitx_started.exists())
            self.assertFalse(any(p.name.startswith(("controller.atok-gui-", "worker.atok-gui-"))
                                 for p in self.state.iterdir()))
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_created_exact_worker_container_is_removed(self):
        self._install_docker("created-container")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.state / "worker-no-ready")
            stdout, stderr = self._communicate(proc, timeout=10)
            self.assertEqual(proc.returncode, 1, stderr)
            self.assertIn("Cleanup verified", stdout)
            calls = self.calls.read_text().splitlines()
            self.assertTrue(any(line.startswith("rm atok-gui-worker-") for line in calls))
            self.assertFalse(any(p.name.startswith(("worker.atok-gui-", "created.atok-gui-"))
                                 for p in self.state.iterdir()))
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_delayed_create_after_controller_stop_is_caught(self):
        self._install_docker("delayed-create")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.fcitx_started)
            self._wait_for_ready(proc)
            proc.send_signal(2)
            self._wait_for_marker(self.state / "worker-stop-first")
            (self.state / "allow-delayed-create").touch()
            stdout, stderr = self._communicate(proc, timeout=12)
            self.assertEqual(proc.returncode, 130, stderr)
            self.assertIn("Cleanup verified", stdout)
            self.assertTrue((self.state / "delayed-create-complete").exists())
            self.assertFalse(any(p.name.startswith(("worker.atok-gui-", "controller.atok-gui-"))
                                 for p in self.state.iterdir()))
            self.assertTrue(any(line.startswith("stop atok-gui-worker-")
                                for line in self.calls.read_text().splitlines()))
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_unsafe_scratch_root_fails_before_session_creation(self):
        scratch = pathlib.Path("/tmp/opencode")
        original_mode = scratch.stat().st_mode & 0o777
        try:
            scratch.chmod(0o755)
            result = subprocess.run(["sh", str(SCRIPT)], env=self.env, text=True,
                                    capture_output=True, timeout=8)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("must exist as a non-symlink directory", result.stderr)
            self.assertFalse(self.calls.exists())
        finally:
            scratch.chmod(original_mode)

    def test_sigterm_stops_trial_fcitx_before_named_containers(self):
        self._install_docker("normal")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.fcitx_started)
            self._wait_for_ready(proc)
            proc.send_signal(15)
            stdout, stderr = self._communicate(proc, timeout=10)
            self.assertEqual(proc.returncode, 143, stderr)
            self.assertIn("Cleanup verified", stdout)
            events = self.events.read_text().splitlines()
            self.assertLess(events.index("fcitx-stop"),
                            next(i for i, e in enumerate(events) if e.startswith("docker-stop atok-gui-controller-")))
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_unexpected_fcitx_process_during_trial_is_left_untouched(self):
        self._run_unexpected_fcitx_marker(self.running, "Unexpected fcitx5 process")

    def test_unexpected_bus_owner_pid_during_trial_is_left_untouched(self):
        self._run_unexpected_fcitx_marker(self.bus_owner, "Unexpected session-bus Fcitx5 owner")

    def _run_unexpected_fcitx_marker(self, marker, diagnostic):
        self._install_docker("normal")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            self._wait_for_marker(self.fcitx_started)
            self._wait_for_ready(proc)
            marker.touch()
            stdout, stderr = self._communicate(proc, timeout=10)
            self.assertEqual(proc.returncode, 1, stderr)
            self.assertIn(diagnostic, stderr)
            self.assertIn("left untouched", stderr)
            self.assertIn("CLEANUP INCOMPLETE", stderr)
            self.assertNotIn("Cleanup verified", stdout)
            self.assertTrue(marker.exists(), "runner must never terminate an unexpected host Fcitx")
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_addon_hash_mismatch_fails_closed(self):
        self._install_docker("bad-addon-hash")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not self.fcitx_started.exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            if not self.fcitx_started.exists():
                self._fail_before_fcitx_start(proc)
            self._wait_for_owner_checks(2)
            self.assertIsNone(proc.poll(), "hash mismatch must not be accepted as ready")
            proc.send_signal(2)
            stdout, stderr = self._communicate(proc)
            self.assertEqual(proc.returncode, 130, stderr)
            self.assertNotIn("process, D-Bus owner PID, mapped addon path and file hash verified",
                             stdout)
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_legacy_schema2_gate_is_required_before_fcitx_start(self):
        (self.artifacts / "build64/CMakeCache.txt").unlink()
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            stdout, stderr = self._communicate(proc, timeout=8)
            self.assertEqual(proc.returncode, 1, stdout + stderr)
            self.assertIn("legacy snapshot lacks its schema-2 compatibility build gate", stderr)
            self.assertFalse(self.fcitx_started.exists())
        finally:
            self._stop_test_process(proc)

    def test_worker_stop_failure_uses_exact_name_kill_fallback(self):
        self._install_docker("stop-failure")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not self.fcitx_started.exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            self.assertTrue(self.fcitx_started.exists())
            self._wait_for_ready(proc)
            proc.send_signal(2)
            stdout, stderr = self._communicate(proc, timeout=10)
            self.assertEqual(proc.returncode, 130, stderr)
            self.assertIn("Cleanup verified", stdout)
            calls = self.calls.read_text().splitlines()
            self.assertTrue(any(x.startswith("stop atok-gui-worker-") for x in calls))
            self.assertTrue(any(x.startswith("kill atok-gui-worker-") for x in calls))
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_controller_stop_failure_still_stops_inner_worker(self):
        self._install_docker("controller-stop-failure")
        proc = subprocess.Popen([ "sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not self.fcitx_started.exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            self.assertTrue(self.fcitx_started.exists())
            self._wait_for_ready(proc)
            proc.send_signal(2)
            stdout, stderr = self._communicate(proc, timeout=10)
            self.assertEqual(proc.returncode, 130, stderr)
            self.assertIn("Cleanup verified", stdout)
            calls = self.calls.read_text().splitlines()
            self.assertTrue(any(x.startswith("stop atok-gui-worker-") for x in calls))
            self.assertTrue(any(x.startswith("stop atok-gui-controller-") for x in calls))
            self.assertTrue(any(x.startswith("kill atok-gui-controller-") for x in calls))
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_cleanup_failure_never_claims_success(self):
        self._install_docker("query-failure-on-cleanup")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not self.fcitx_started.exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            self.assertTrue(self.fcitx_started.exists())
            self._wait_for_ready(proc)
            proc.send_signal(2)
            stdout, stderr = self._communicate(proc)
            self.assertNotEqual(proc.returncode, 0)
            self.assertNotIn("Cleanup verified", stdout)
            self.assertIn("CLEANUP INCOMPLETE", stderr)
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)

    def test_second_sigint_during_cleanup_is_ignored_until_verification(self):
        self._install_docker("second-signal-delay")
        proc = subprocess.Popen(["sh", str(SCRIPT)], env=self.env,
                                text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 8
            while not self.fcitx_started.exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            self.assertTrue(self.fcitx_started.exists())
            self._wait_for_ready(proc)
            proc.send_signal(2)
            deadline = time.monotonic() + 5
            while not (self.state / "stop-delay").exists() and time.monotonic() < deadline:
                if proc.poll() is not None:
                    break
                time.sleep(0.05)
            self.assertTrue((self.state / "stop-delay").exists())
            proc.send_signal(2)
            stdout, stderr = self._communicate(proc, timeout=10)
            self.assertEqual(proc.returncode, 130, stderr)
            self.assertIn("Cleanup verified", stdout)
            session = self._new_session_from_output(stdout)
            shutil.rmtree(session)
        finally:
            self._stop_test_process(proc)


if __name__ == "__main__":
    unittest.main()
