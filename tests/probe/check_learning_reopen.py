#!/usr/bin/env python3
"""Real-LE acceptance test: candidate learning survives a process reopen.

Run inside the development container; the runner must start an offline,
fresh-tmpfs product container. A failure is evidence, not permission to
synthesize candidates or substitute a pre-existing dictionary.
"""
import json
import pathlib
import subprocess
import sys


root = pathlib.Path(__file__).resolve().parents[2]
if len(sys.argv) != 2:
    raise SystemExit("usage: check_learning_reopen.py NEW_OUTPUT_DIRECTORY")
output = pathlib.Path(sys.argv[1]).resolve()
subprocess.run(
    [sys.executable, str(root / "tools/probe/run_learning_reopen.py"),
     "--output-dir", str(output)],
    check=True,
)
report = json.loads((output / "summary.json").read_text())
assert report["fresh_tmpfs"] is True
assert report["same_container"] is True
assert report["separate_processes"] is True
assert report["exit_style"] == "quick-after-closeif"
assert report["baseline_first"] != report["committed"]
assert report["committed"] == "幹事"
assert report["same_session_first"] == report["committed"]
assert report["reopened_first"] == report["committed"], report
for phase in ("learn", "reopen"):
    assert report[phase + "_exit_status"] == 0, report
    assert report[phase + "_close_desktop"] == 1, report
    assert report[phase + "_close_if"] == 1, report
    assert (output / (phase + ".log")).is_file()
print("PASS: real-LE learning survived CloseIF and a separate-process reopen")
print("NOTE: quick exit bypasses ELF destructors; this is not normal-exit proof")
