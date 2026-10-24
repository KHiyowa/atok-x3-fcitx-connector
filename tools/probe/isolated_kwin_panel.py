#!/usr/bin/env python3
"""Real KWin v1 panel placement/handover probe; isolated container only."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[2]
REGISTRY_PATH = ROOT / "tools/probe/isolated_kwin_registry.py"
_spec = importlib.util.spec_from_file_location("isolated_kwin_registry", REGISTRY_PATH)
registry = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(registry)

STARTUP_TIMEOUT = 35
COMMAND_TIMEOUT = 8
MINIMAL_PATH = registry.MINIMAL_PATH


class Controller:
    def __init__(self, child, path, env):
        self.child = child
        self.path = path
        self.env = env
        self.sock = None

    def connect(self, deadline):
        while time.monotonic() < deadline:
            if self.child.poll() is not None:
                raise RuntimeError("Wayland helper exited before control socket")
            client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            client.settimeout(0.2)
            try:
                client.connect(str(self.path))
                self.sock = client
                self.sock.settimeout(COMMAND_TIMEOUT)
                return
            except OSError:
                client.close()
                time.sleep(0.025)
        raise TimeoutError("timed out connecting to Wayland helper control socket")

    def command(self, line):
        if not self.sock:
            raise RuntimeError("controller is not connected")
        self.sock.sendall(line.encode("ascii") + b"\n")
        response = bytearray()
        while not response.endswith(b"\n"):
            chunk = self.sock.recv(64)
            if not chunk:
                raise RuntimeError("helper closed control connection")
            response.extend(chunk)
            if len(response) > 64:
                raise RuntimeError("invalid control response")
        if response != b"ok\n":
            raise RuntimeError("helper rejected command: " + line)

    def close(self):
        if self.sock:
            self.sock.close()
            self.sock = None


def wait_for_socket(path, compositor, deadline):
    while time.monotonic() < deadline:
        if path.exists():
            return
        if compositor.poll() is not None:
            raise RuntimeError("KWin exited before creating Wayland socket")
        time.sleep(0.025)
    raise TimeoutError("timed out waiting for KWin Wayland socket")


def dbus_load_script(path, tag, env):
    result = registry.run(["dbus-send", "--session", "--print-reply",
        "--dest=org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting.loadScript",
        "string:" + str(path), "string:" + tag], env=env, timeout=8)
    match = re.search(r"int32\s+(-?\d+)", result.stdout)
    if not match or int(match.group(1)) < 0:
        raise RuntimeError("KWin rejected isolated test script load")
    script_id = int(match.group(1))
    registry.run(["dbus-send", "--session", "--print-reply",
        "--dest=org.kde.KWin", "/Scripting/Script%d" % script_id,
        "org.kde.kwin.Script.run"], env=env, timeout=8)


def wait_kwin_dbus(env, compositor, deadline):
    while time.monotonic() < deadline:
        if compositor.poll() is not None:
            raise RuntimeError("KWin exited before acquiring its private D-Bus name")
        result = registry.run(["dbus-send", "--session", "--print-reply",
            "--dest=org.freedesktop.DBus", "/", "org.freedesktop.DBus.NameHasOwner",
            "string:org.kde.KWin"], env=env, timeout=2, check=False)
        if result.returncode == 0 and "boolean true" in result.stdout:
            return
        time.sleep(0.05)
    raise TimeoutError("timed out waiting for KWin on private D-Bus")


def latest_observation(log_path):
    try:
        lines = log_path.read_text(errors="replace").splitlines()
    except OSError:
        return None
    for line in reversed(lines):
        marker = "ATOK_PANEL "
        at = line.find(marker)
        if at < 0:
            continue
        try:
            sample = json.loads(line[at + len(marker):])
        except (ValueError, TypeError):
            continue
        required = {"panel_count", "panel", "client_buffer", "client_active"}
        debug_keys = {"panel_candidates", "panel_visible", "panel_ready",
                      "panel_ready_known",
                      "panel_candidate_geometry", "panel_candidate_visible",
                      "panel_candidate_ready_known", "panel_candidate_ready_value"}
        allowed = required | debug_keys
        if not required.issubset(sample) or not set(sample).issubset(allowed):
            continue
        if type(sample["panel_count"]) is not int or sample["panel_count"] < 0:
            continue
        if type(sample["client_active"]) is not bool:
            continue
        if any(type(sample.get(key, 0)) is not int or sample.get(key, 0) < 0
               for key in ("panel_candidates", "panel_visible", "panel_ready")):
            continue
        if any(type(sample.get(key, False)) is not bool
               for key in ("panel_candidate_visible", "panel_candidate_ready_known",
                           "panel_candidate_ready_value")):
            continue
        candidate_geometry = sample.get("panel_candidate_geometry")
        if candidate_geometry is not None and (not isinstance(candidate_geometry, list) or
                len(candidate_geometry) != 4 or any(type(n) not in (int, float)
                or not abs(n) < 100000 for n in candidate_geometry)):
            continue
        valid = True
        for key in ("panel", "client_buffer"):
            value = sample[key]
            if value is not None and (not isinstance(value, list) or len(value) != 4 or
                    any(type(n) not in (int, float) or not abs(n) < 100000 for n in value)):
                valid = False
        if valid:
            return sample
    return None


def wait_sample(log_path, step, caret, panel_count, dimensions=None,
                require_active=False, timeout=12, different_client_from=None):
    deadline = time.monotonic() + timeout
    previous = None
    stable = 0
    while time.monotonic() < deadline:
        observed = latest_observation(log_path)
        if observed:
            matches = observed["panel_count"] == panel_count
            matches = matches and (not require_active or observed["client_active"])
            if different_client_from is not None and observed["client_buffer"] is not None:
                matches = matches and observed["client_buffer"][:2] != different_client_from[:2]
            elif different_client_from is not None:
                matches = False
            if panel_count:
                matches = matches and observed["panel"] is not None and observed["client_buffer"] is not None
                if dimensions:
                    matches = matches and observed["panel"][2:] == dimensions
                if caret is not None and observed["panel"] and observed["client_buffer"]:
                    p, c = observed["panel"], observed["client_buffer"]
                    matches = matches and abs(p[0] - c[0] - caret[0]) <= 2
                    matches = matches and abs(p[1] - c[1] - caret[1] - caret[3]) <= 2
            if matches:
                key = json.dumps(observed, sort_keys=True)
                stable = stable + 1 if key == previous else 1
                previous = key
                if stable >= 3:
                    return {"step": step, "panel_count": observed["panel_count"],
                            "panel": observed["panel"], "caret": caret,
                            "client_buffer": observed["client_buffer"],
                            "client_active": observed["client_active"]}
            else:
                stable = 0
                previous = None
        time.sleep(0.025)
    raise TimeoutError("KWin observer did not reach stable state: " + step)


def build_helper(build_dir, env):
    registry.run(["cmake", "-S", str(ROOT / "tools/probe"), "-B", str(build_dir),
                  "-DCMAKE_BUILD_TYPE=Release"], env=env, timeout=35)
    registry.run(["cmake", "--build", str(build_dir), "--parallel", "2"],
                 env=env, timeout=45)
    helper = build_dir / "kwin_panel_helper"
    if not helper.is_file() or not os.access(helper, os.X_OK):
        raise RuntimeError("isolated Wayland helper build did not produce executable")
    return helper


def preserve_panel_diagnostics(log_path, reason):
    try:
        if not log_path.is_file() or log_path.stat().st_size == 0:
            return
        parent = Path("/tmp/opencode")
        parent.mkdir(mode=0o700, exist_ok=True)
        target = parent / ("atok-kwin-panel-failure-%d-%d.log" %
                           (time.time_ns(), os.getpid()))
        fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as stream:
            stream.write(log_path.read_bytes())
        print("kwin panel diagnostic log: %s (%s)" % (target, reason),
              file=sys.stderr)
    except OSError as error:
        print("could not preserve KWin panel diagnostics: %s" % error,
              file=sys.stderr)


def probe():
    parent = Path("/tmp/opencode")
    try:
        parent.mkdir(mode=0o700, exist_ok=True)
        if not parent.is_dir():
            raise OSError
    except OSError:
        parent = Path(tempfile.gettempdir())
    root = Path(tempfile.mkdtemp(prefix="atok-kwin-panel-", dir=str(parent)))
    root.chmod(0o700)
    log_path = root / "kwin-stderr.log"
    children = []
    controllers = []
    log_stream = None
    report = None
    failure = None
    try:
        dirs = {"HOME": root / "home", "XDG_CONFIG_HOME": root / "config",
                "XDG_DATA_HOME": root / "data", "XDG_CACHE_HOME": root / "cache",
                "XDG_STATE_HOME": root / "state", "XDG_RUNTIME_DIR": root / "runtime"}
        for directory in dirs.values():
            directory.mkdir(mode=0o700)
        env = {"PATH": MINIMAL_PATH, "LANG": "C.UTF-8", "LC_ALL": "C.UTF-8",
               "XDG_SESSION_TYPE": "wayland", "QT_QPA_PLATFORM": "wayland",
               "QT_QUICK_BACKEND": "software", "LIBGL_ALWAYS_SOFTWARE": "1",
               "KWIN_COMPOSE": "Q", "ATOK_ISOLATED_KWIN_TEST": "1",
               "ATOK_KWIN_BUS_SESSION": "1"}
        if not os.environ.get("DBUS_SESSION_BUS_ADDRESS"):
            raise RuntimeError("private dbus-run-session address is missing")
        env["DBUS_SESSION_BUS_ADDRESS"] = os.environ["DBUS_SESSION_BUS_ADDRESS"]
        env.update({key: str(value) for key, value in dirs.items()})
        private_bus = registry.private_bus_session()
        if not private_bus:
            raise RuntimeError("private D-Bus session validation failed")
        version = registry.compositor_version(env)
        registry.check_options(env)
        helper = build_helper(root / "build", env)

        socket_name = "atok-kwin-panel"
        wayland_socket = dirs["XDG_RUNTIME_DIR"] / socket_name
        im_control_path = dirs["XDG_RUNTIME_DIR"] / "im.control"
        client_control_path = dirs["XDG_RUNTIME_DIR"] / "client.control"
        im_wrapper = root / "inputmethod-wrapper"
        im_wrapper.write_text("#!/bin/sh\nexec " + shlex.quote(str(helper)) +
                              " inputmethod --control " + shlex.quote(str(im_control_path)) + "\n")
        im_wrapper.chmod(0o700)
        observer = ROOT / "tools/probe/kwin_panel_observer.js"
        move_once = ROOT / "tools/probe/kwin_panel_move_once.js"
        fd = os.open(log_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        log_stream = os.fdopen(fd, "wb")
        try:
            compositor = subprocess.Popen(["kwin_wayland", "--virtual", "--no-lockscreen",
                "--socket", socket_name, "--inputmethod", str(im_wrapper)], env=env,
                stdout=subprocess.DEVNULL, stderr=log_stream, start_new_session=True)
        finally:
            log_stream.close()
            log_stream = None
        children.append(compositor)
        startup_deadline = time.monotonic() + STARTUP_TIMEOUT
        wait_for_socket(wayland_socket, compositor, startup_deadline)
        wait_kwin_dbus(env, compositor, startup_deadline)
        client_env = env.copy()
        client_env["WAYLAND_DISPLAY"] = socket_name

        dbus_load_script(observer, "atok-panel-observer-" + str(os.getpid()), env)
        im_controller = Controller(compositor, im_control_path, client_env)
        im_controller.connect(startup_deadline)
        controllers.append(im_controller)

        client = subprocess.Popen([str(helper), "client", "--control", str(client_control_path)],
            env=client_env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
            start_new_session=True)
        children.append(client)
        client_controller = Controller(client, client_control_path, client_env)
        client_controller.connect(time.monotonic() + STARTUP_TIMEOUT)
        controllers.append(client_controller)
        # The helper opens its control listener only after xdg configure and
        # text-input enter, so the connection proves client activation.
        client_ready_sample = wait_sample(log_path, "client_ready", None, 0,
                                          require_active=True)

        samples = []
        caret = [30, 40, 2, 18]
        im_controller.command("candidate")
        samples.append(wait_sample(log_path, "candidate", caret, 1, [160, 40], True))
        im_controller.command("unmap")
        samples.append(wait_sample(log_path, "unmapped", caret, 0))
        im_controller.command("anchor")
        anchor_sample = wait_sample(log_path, "anchor", caret, 1, [1, 1], True)
        samples.append(anchor_sample)

        caret = [70, 90, 2, 18]
        client_controller.command("caret 70 90 2 18")
        caret_moved = wait_sample(log_path, "caret_moved", caret, 1, [1, 1], True)
        samples.append(caret_moved)
        dbus_load_script(move_once, "atok-panel-move-" + str(os.getpid()), env)
        moved = wait_sample(log_path, "window_moved", caret, 1, [1, 1], True,
                            different_client_from=caret_moved["client_buffer"])
        samples.append(moved)

        im_controller.command("unmap")
        wait_sample(log_path, "unmapped_after_move", caret, 0)
        im_controller.command("candidate")
        samples.append(wait_sample(log_path, "candidate_restored", caret, 1, [160, 40], True))
        im_controller.command("unmap")
        samples.append(wait_sample(log_path, "unmapped_final", caret, 0))
        im_controller.command("anchor")
        wait_sample(log_path, "anchor_before_disable", caret, 1, [1, 1], True)
        client_controller.command("disable")
        samples.append(wait_sample(log_path, "disabled", caret, 0))
        client_controller.command("enable")
        # Wait for reactivation before asking the production anchor to remap.
        wait_sample(log_path, "client_reenabled", None, 0, require_active=True)
        im_controller.command("anchor")
        wait_sample(log_path, "anchor_after_enable", caret, 1, [1, 1], True)
        client_controller.command("destroy")
        samples.append(wait_sample(log_path, "client_destroyed", caret, 0))

        client_controller.command("quit")
        im_controller.command("quit")
        client_controller.close()
        im_controller.close()
        client_rc = client.wait(timeout=8)
        if client_rc != 0:
            raise RuntimeError("client helper exited with status %d" % client_rc)
        # KWin remains alive until teardown; helper wrapper is part of its group.
        production_anchor = (anchor_sample["panel_count"] == 1 and
                             anchor_sample["panel"] is not None and
                             anchor_sample["panel"][2:] == [1, 1])
        report = {"schema": 1, "backend": "virtual", "private_bus": True,
                  "fresh_home": dirs["HOME"].is_dir() and
                      dirs["HOME"].stat().st_mode & 0o777 == 0o700,
                  "real_compositor": compositor.poll() is None,
                  "compositor_version": version, "production_anchor": production_anchor,
                  "samples": samples, "teardown_clean": False}
    except Exception as error:
        failure = error
        preserve_panel_diagnostics(log_path, "isolated panel probe failed: " + str(error))
    finally:
        for controller in reversed(controllers):
            controller.close()
        if log_stream:
            log_stream.close()
        registry.teardown(children, root)

    teardown_clean = all(child.poll() is not None for child in children) and not root.exists()
    if failure:
        raise failure
    if report is None:
        raise RuntimeError("panel probe did not produce a report")
    report["teardown_clean"] = teardown_clean
    if not teardown_clean:
        raise RuntimeError("isolated process/temp teardown was not clean")
    return report


def main():
    if os.environ.get("ATOK_ISOLATED_KWIN_TEST") != "1":
        raise SystemExit("refusing: run only in the isolated KWin test container")
    if os.environ.get("ATOK_KWIN_BUS_SESSION") != "1":
        env = os.environ.copy()
        env["ATOK_KWIN_BUS_SESSION"] = "1"
        os.execvpe("dbus-run-session", ["dbus-run-session", "--", sys.executable,
            os.path.abspath(__file__), *sys.argv[1:]], env)
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    output = Path(args.output)
    fd = os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        result = probe()
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            fd = -1
            json.dump(result, stream, sort_keys=True)
            stream.write("\n")
    finally:
        if fd >= 0:
            os.close(fd)


if __name__ == "__main__":
    main()
