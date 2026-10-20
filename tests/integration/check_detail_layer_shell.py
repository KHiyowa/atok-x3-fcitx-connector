#!/usr/bin/env python3
"""Observe the experimental viewer as a native Wayland layer surface.

This starts a private headless sway/pixman compositor inside the test container.
It never connects to the host's Wayland or KWin. WAYLAND_DEBUG=1 is used to
check the generated zwlr_layer_shell_v1 requests, and sway's tree is checked to
ensure that the viewer did not fall back to an xdg-toplevel.

Limitation: this observes the wire role/configuration, not KWin's focus policy
or a real desktop session.
"""
import argparse
import json
import os
import shutil
import stat as stat_module
import struct
import subprocess
import sys
import tempfile
import time


def frame(obj):
    payload = json.dumps(obj, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    return struct.pack(">I", len(payload)) + payload


def display_frame():
    return frame({
        "version": 1,
        "action": "display",
        "token": "layer-test",
        "identity": {
            "session": 1,
            "contextGeneration": 1,
            "compositionGeneration": 1,
            "ordinal": 1,
            "dictionaryId": "homonym",
        },
        "format": "plain",
        "kind": "同音語用例",
        "heading": "見出し",
        "dictionaries": [{"id": "homonym", "name": "用例", "body": "本文"}],
    })


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--viewer", required=True)
    parser.add_argument("--out", default=None)
    args = parser.parse_args()

    if not (shutil.which("sway") and shutil.which("swaymsg")):
        raise SystemExit("SKIP: sway/swaymsg are not installed")
    out = args.out or tempfile.mkdtemp(prefix="atok-layer-shell-")
    os.makedirs(out, exist_ok=True)
    runtime = os.path.join(out, "runtime")
    os.makedirs(runtime, mode=0o700, exist_ok=True)
    os.chmod(runtime, 0o700)
    # wlroots creates the server socket with an auto-generated name; discover
    # it after startup rather than assuming WAYLAND_DISPLAY is honoured.
    for name in os.listdir(runtime):
        if name.startswith("wayland-"):
            try:
                os.unlink(os.path.join(runtime, name))
            except FileNotFoundError:
                pass
    config = os.path.join(out, "sway.conf")
    with open(config, "w", encoding="utf-8") as handle:
        handle.write("output * bg #000000 solid_color\n")

    env = os.environ.copy()
    env.update({
        "XDG_RUNTIME_DIR": runtime,
        "XDG_SESSION_TYPE": "wayland",
        "XDG_CURRENT_DESKTOP": "sway",
        "WLR_BACKENDS": "headless",
        "WLR_HEADLESS_OUTPUTS": "1",
        "WLR_RENDERER": "pixman",
        "WLR_LIBINPUT_NO_DEVICES": "1",
        "WLR_NO_HARDWARE_CURSORS": "1",
        "LIBGL_ALWAYS_SOFTWARE": "1",
    })
    sway_log = open(os.path.join(out, "sway.log"), "wb")
    sway = subprocess.Popen(["sway", "--config", config, "--debug"],
                            env=env, stdout=sway_log, stderr=subprocess.STDOUT)
    viewer = None
    try:
        deadline = time.time() + 15
        wayland_name = None
        while time.time() < deadline and not wayland_name:
            if sway.poll() is not None:
                raise AssertionError("headless sway exited during startup")
            for name in os.listdir(runtime):
                path = os.path.join(runtime, name)
                if name.startswith("wayland-") and not name.endswith(".lock") \
                        and os.path.exists(path) and stat_module.S_ISSOCK(os.stat(path).st_mode):
                    wayland_name = name
                    break
            if not wayland_name:
                time.sleep(0.1)
        if not wayland_name:
            raise AssertionError("headless sway did not create a Wayland socket")
        ipc = None
        while time.time() < deadline and not ipc:
            for name in os.listdir(runtime):
                if name.startswith("sway-ipc.") and name.endswith(".sock"):
                    ipc = os.path.join(runtime, name)
                    break
            if not ipc:
                time.sleep(0.1)
        if not ipc:
            raise AssertionError("headless sway did not create its IPC socket")

        viewer_env = os.environ.copy()
        viewer_env.update({
            "XDG_RUNTIME_DIR": runtime,
            "WAYLAND_DISPLAY": wayland_name,
            "QT_QPA_PLATFORM": "wayland",
            "QT_LOGGING_RULES": "*.debug=false",
            "ATOK_FCITX_TRACE_DETAIL": "1",
            "WAYLAND_DEBUG": "1",
            "LIBGL_ALWAYS_SOFTWARE": "1",
        })
        viewer = subprocess.Popen([args.viewer], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                  env=viewer_env)
        viewer.stdin.write(display_frame())
        viewer.stdin.flush()
        time.sleep(2)

        tree = subprocess.run(["swaymsg", "-s", ipc, "-t", "get_tree", "-r"],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              timeout=10)
        with open(os.path.join(out, "sway-tree.json"), "wb") as handle:
            handle.write(tree.stdout)
        if tree.returncode != 0:
            raise AssertionError("swaymsg failed: %r" % tree.stderr[-1000:])
        if b"ATOK" in tree.stdout or b"atok-detail-viewer" in tree.stdout:
            raise AssertionError("viewer appeared as an xdg-toplevel in sway's tree")

        viewer.stdin.close()
        stdout, stderr = viewer.communicate(timeout=15)
        with open(os.path.join(out, "viewer.stdout"), "wb") as handle:
            handle.write(stdout or b"")
        with open(os.path.join(out, "viewer.stderr"), "wb") as handle:
            handle.write(stderr or b"")
        if viewer.returncode != 0:
            raise AssertionError("viewer exited %d: %r" % (viewer.returncode, (stderr or b"")[-2000:]))
        for marker in (
            b"event=startup backend=layer layer_protocol=1 layer_shell=1",
            b"event=display",
            b"zwlr_layer_shell_v1",
            b"get_layer_surface",
            b', 2, "atok-detail-viewer")',
            b"set_anchor(9)",
            b"set_exclusive_zone(0)",
            b"set_margin(12, 12, 0, 0)",
            b"set_keyboard_interactivity(0)",
        ):
            if marker not in (stderr or b""):
                raise AssertionError("missing %r in viewer output: %r" % (marker, (stderr or b"")[-4000:]))
        for marker in (b"xdg_toplevel", b"Failed to initialize layer-shell integration",
                       b"is not a wayland window"):
            if marker in (stderr or b""):
                raise AssertionError("unexpected %r in viewer output: %r" % (marker, (stderr or b"")[-4000:]))
        print("PASS headless sway layer surface (role=zwlr_layer_shell_v1, keyboard_interactivity=0, no xdg-toplevel)")
        print("evidence: %s" % out)
        return 0
    finally:
        if viewer is not None and viewer.poll() is None:
            viewer.kill()
            viewer.wait()
        if sway.poll() is None:
            sway.terminate()
            try:
                sway.wait(timeout=5)
            except subprocess.TimeoutExpired:
                sway.kill()
                sway.wait()
        sway_log.close()


if __name__ == "__main__":
    sys.exit(main())
