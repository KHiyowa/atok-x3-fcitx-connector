#!/usr/bin/env python3
"""Measure KWin's normal and input-method Wayland registry in isolation.

This runner only works inside the product-free KWin probe container. It clears
desktop-session variables, creates fresh HOME/XDG/runtime directories, starts
KWin on a private virtual backend and private D-Bus, then compares the registry
seen by an ordinary client with the one seen by KWin's dedicated
`--inputmethod` client.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time


CLIENT_TIMEOUT = 10
STARTUP_TIMEOUT = 30
REQUIRED_OPTIONS = ("--virtual", "--no-lockscreen", "--socket", "--inputmethod")
INTERFACES = ("wl_compositor", "zwp_input_panel_v1", "zwp_input_method_v1",
              "zwp_input_method_manager_v2")
MINIMAL_PATH = "/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"


def run(argv, *, env, timeout=CLIENT_TIMEOUT, check=True, stderr=None):
    return subprocess.run(argv, env=env, timeout=timeout, check=check,
                          stdout=subprocess.PIPE, stderr=stderr, text=True)


def registry(text):
    return {name: bool(re.search(r"\binterface:\s*['\"]" + re.escape(name) +
                                 r"['\"]", text)) for name in INTERFACES}


def private_bus_session():
    """Prove the isolated bus created by the main-entry re-exec answers."""
    if os.environ.get("ATOK_KWIN_BUS_SESSION") != "1":
        return False
    address = os.environ.get("DBUS_SESSION_BUS_ADDRESS", "")
    if not address:
        return False
    probe = run(["dbus-send", "--session", "--print-reply",
                 "--dest=org.freedesktop.DBus", "/",
                 "org.freedesktop.DBus.GetId"], env=dict(os.environ),
                check=False)
    return probe.returncode == 0 and "string" in probe.stdout


def compositor_version(env):
    result = run(["kwin_wayland", "--version"], env=env)
    for line in result.stdout.splitlines():
        if re.match(r"^kwin\s+\S+", line.strip()):
            return line.strip()
    raise RuntimeError("could not determine the KWin version")


def check_options(env):
    result = run(["kwin_wayland", "--help"], env=env, check=False)
    text = result.stdout
    missing = [option for option in REQUIRED_OPTIONS if option not in text]
    if missing:
        raise RuntimeError("KWin is missing required option(s): " + " ".join(missing))


def write_wrapper(path, capture):
    state = capture.with_name(capture.name + ".state")
    path.write_text(
        "#!/bin/sh\n"
        "out='" + str(capture) + "'\n"
        "tmp=\"$out.part.$$\"; state='" + str(state) + "'\n"
        "wayland-info >\"$tmp\" 2>&1; rc=$?\n"
        "if [ -n \"${DBUS_SESSION_BUS_ADDRESS:-}\" ]; then bus=present; else bus=absent; fi\n"
        "printf 'rc=%s\\nbus=%s\\ndone=1\\n' \"$rc\" \"$bus\" > \"$tmp.state\"\n"
        "mv \"$tmp\" \"$out\"; mv \"$tmp.state\" \"$state\"\n")
    path.chmod(0o700)
    return state


def wait_for(path, compositor, deadline, what):
    while time.monotonic() < deadline:
        if path.exists():
            return
        if compositor.poll() is not None:
            raise RuntimeError("KWin exited before " + what)
        time.sleep(0.05)
    raise TimeoutError("timed out waiting for " + what)


def teardown(children, temp):
    for child in reversed(children):
        # Popen tracks only the session leader. It may already have exited
        # while helpers it started remain in its process group, so always
        # signal the group created by start_new_session=True.
        try:
            os.killpg(child.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
        if child.poll() is None:
            try:
                child.wait(timeout=5)
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                child.wait(timeout=5)
    if temp is not None:
        shutil.rmtree(temp, ignore_errors=True)


def preserve_diagnostics(kwin_log, reason):
    """Keep a product-free KWin log outside the ephemeral runtime on failure."""
    try:
        if kwin_log.stat().st_size == 0:
            return
        parent = Path("/tmp/opencode")
        parent.mkdir(mode=0o700, exist_ok=True)
        target = parent / ("atok-kwin-isolated-failure-%d-%d.log"
                           % (int(time.time()), os.getpid()))
        fd = os.open(target, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "wb") as stream:
            stream.write(kwin_log.read_bytes())
        print("kwin diagnostic log: %s (%s)" % (target, reason), file=sys.stderr)
    except OSError as error:
        print("could not preserve kwin diagnostic log: %s" % error, file=sys.stderr)


def probe():
    temp_parent = Path("/tmp/opencode")
    try:
        temp_parent.mkdir(mode=0o700, exist_ok=True)
        if not temp_parent.is_dir():
            raise OSError
    except OSError:
        temp_parent = Path(tempfile.gettempdir())
    root = Path(tempfile.mkdtemp(prefix="atok-kwin-isolated-", dir=str(temp_parent)))
    root.chmod(0o700)
    kwin_log = root / "kwin-stderr.log"
    children = []
    try:
        home = root / "home"
        dirs = {"HOME": home,
                "XDG_CONFIG_HOME": root / "config",
                "XDG_DATA_HOME": root / "data",
                "XDG_CACHE_HOME": root / "cache",
                "XDG_STATE_HOME": root / "state",
                "XDG_RUNTIME_DIR": root / "runtime"}
        for directory in dirs.values():
            directory.mkdir(mode=0o700)
        env = {
            "PATH": MINIMAL_PATH,
            "LANG": "C.UTF-8",
            "LC_ALL": "C.UTF-8",
            "XDG_SESSION_TYPE": "wayland",
            "QT_QPA_PLATFORM": "wayland",
            "QT_QUICK_BACKEND": "software",
            "LIBGL_ALWAYS_SOFTWARE": "1",
            "KWIN_COMPOSE": "Q",
            "ATOK_ISOLATED_KWIN_TEST": "1",
            "ATOK_KWIN_BUS_SESSION": "1",
        }
        # This value came from the dbus-run-session re-exec above; do not read
        # or inherit an ambient desktop bus from the invoking shell.
        if os.environ.get("DBUS_SESSION_BUS_ADDRESS"):
            env["DBUS_SESSION_BUS_ADDRESS"] = os.environ["DBUS_SESSION_BUS_ADDRESS"]
        env.update({key: str(value) for key, value in dirs.items()})

        private_bus = private_bus_session()
        version = compositor_version(env)
        check_options(env)

        socket_name = "atok-kwin-test"
        socket_path = dirs["XDG_RUNTIME_DIR"] / socket_name
        capture = root / "privileged-registry.txt"
        state = write_wrapper(root / "inputmethod-wrapper", capture)

        fd = os.open(kwin_log, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        log_stream = os.fdopen(fd, "wb")
        try:
            compositor = subprocess.Popen(
                ["kwin_wayland", "--virtual", "--no-lockscreen",
                 "--socket", socket_name, "--inputmethod",
                 str(root / "inputmethod-wrapper")],
                env=env, stdout=subprocess.DEVNULL, stderr=log_stream,
                start_new_session=True)
        finally:
            log_stream.close()
        children.append(compositor)

        deadline = time.monotonic() + STARTUP_TIMEOUT
        wait_for(socket_path, compositor, deadline, "creating its Wayland socket")

        client_env = env.copy()
        client_env["WAYLAND_DISPLAY"] = socket_name
        normal_result = run(["wayland-info"], env=client_env)

        wait_for(state, compositor, deadline, "starting the input-method client")
        fields = dict(line.split("=", 1) for line in
                      state.read_text().splitlines() if "=" in line)
        if fields.get("done") != "1":
            raise RuntimeError("input-method capture did not signal completion")
        if fields.get("rc") != "0":
            raise RuntimeError("input-method wayland-info failed with status " +
                               fields.get("rc", "unknown"))
        privileged_text = capture.read_text(errors="replace")
        if not privileged_text.strip():
            raise RuntimeError("input-method registry capture was empty")
        helper_bus = fields.get("bus") == "present"

        packages = run(["dpkg-query", "-W", "-f=${Package}=${Version}\\n",
                        "kwin-wayland", "wayland-utils", "dbus-daemon"],
                       env=env).stdout.splitlines()
        return {
            "schema": 1,
            "backend": "virtual",
            "compositor_version": version,
            "packages": packages,
            "private_bus": bool(private_bus and helper_bus),
            "fresh_home": home.is_dir() and home.stat().st_mode & 0o777 == 0o700,
            "normal": registry(normal_result.stdout),
            "privileged": registry(privileged_text),
        }
    except Exception:
        preserve_diagnostics(kwin_log, "probe failed")
        raise
    finally:
        teardown(children, root)


def main():
    if os.environ.get("ATOK_ISOLATED_KWIN_TEST") != "1":
        raise SystemExit("refusing: run only in the isolated KWin test container")
    if os.environ.get("ATOK_KWIN_BUS_SESSION") != "1":
        env = os.environ.copy()
        env["ATOK_KWIN_BUS_SESSION"] = "1"
        os.execvpe("dbus-run-session",
                   ["dbus-run-session", "--", sys.executable,
                    os.path.abspath(__file__), *sys.argv[1:]], env)
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    output = Path(args.output)
    # Hold the exclusively-created descriptor until the report is complete so
    # a replaced or symlinked path can never receive the measured result.
    fd = os.open(output, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    try:
        report = probe()
        with os.fdopen(fd, "w", encoding="utf-8") as stream:
            fd = -1
            json.dump(report, stream, sort_keys=True)
            stream.write("\n")
    finally:
        if fd >= 0:
            os.close(fd)


if __name__ == "__main__":
    main()
