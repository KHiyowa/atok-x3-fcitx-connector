#!/usr/bin/env python3
"""Check the viewer's metadata-only diagnostics and its default-off policy.

Runs the real viewer under the offscreen QPA with a frame whose body, heading,
kind, token and dictionary id contain a sentinel. The trace must never contain
the sentinel, regardless of whether tracing is enabled.
"""
import argparse
import json
import os
import struct
import subprocess
import sys


def frame(obj):
    payload = json.dumps(obj, separators=(",", ":"), ensure_ascii=False).encode("utf-8")
    return struct.pack(">I", len(payload)) + payload


def identity(generation, ordinal):
    return {
        "session": 7,
        "contextGeneration": 11,
        "compositionGeneration": generation,
        "ordinal": ordinal,
        "dictionaryId": "SECRET-DICT",
    }


def messages():
    display = {
        "version": 1,
        "action": "display",
        "token": "SECRET-TOKEN",
        "identity": identity(1, 1),
        "format": "plain",
        "kind": "SECRET-KIND",
        "heading": "SECRET-HEADING",
        "dictionaries": [
            {"id": "SECRET-DICT", "name": "SECRET-NAME", "body": "SECRET-BODY"}
        ],
    }
    hide = {"version": 1, "action": "hide", "identity": identity(2, 0)}
    return frame(display) + frame(hide)


def run_once(viewer, trace_value):
    env = os.environ.copy()
    env["QT_QPA_PLATFORM"] = "offscreen"
    env.pop("ATOK_FCITX_TRACE_LIFECYCLE", None)
    if trace_value is None:
        env.pop("ATOK_FCITX_TRACE_DETAIL", None)
    else:
        env["ATOK_FCITX_TRACE_DETAIL"] = trace_value
    proc = subprocess.run(
        [viewer],
        input=messages(),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        env=env,
        timeout=20,
    )
    if proc.returncode != 0:
        raise AssertionError("viewer exited %d: %r" % (proc.returncode, proc.stderr[-2000:]))
    stderr = proc.stderr
    if b"SECRET-" in stderr:
        raise AssertionError("trace leaked payload or token text: %r" % stderr[-2000:])
    for name in (b"PATH=", b"WAYLAND_DISPLAY=", b"ATOK_FCITX_TRACE_DETAIL="):
        if name in stderr:
            raise AssertionError("trace appears to dump environment: %r" % name)
    return stderr


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--viewer", required=True)
    parser.add_argument("--default", choices=("on", "off"), required=True)
    args = parser.parse_args()

    cases = [("unset", None), ("0", "0"), ("1", "1")]
    for label, value in cases:
        expected_on = args.default == "on" or value == "1"
        stderr = run_once(args.viewer, value)
        enabled = b"component=viewer" in stderr
        if enabled != expected_on:
            raise AssertionError(
                "%s trace=%s expected %s, got %s: %r"
                % (args.default, label, "on" if expected_on else "off", "on" if enabled else "off",
                   stderr[-2000:])
            )
        if expected_on:
            for marker in (b"event=startup", b"backend=offscreen", b"event=display",
                           b"event=hide", b"session=7", b"context=11", b"generation=1",
                           b"ordinal=1"):
                if marker not in stderr:
                    raise AssertionError("missing %r in trace: %r" % (marker, stderr[-2000:]))
        print("PASS viewer trace default=%s env=%s expected=%s" %
              (args.default, label, "on" if expected_on else "off"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
