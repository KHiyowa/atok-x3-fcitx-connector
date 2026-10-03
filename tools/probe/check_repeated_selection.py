#!/usr/bin/env python3
"""Verify 20 commits against the current AUX page in one diagnostic session.

Candidate ordinals can change meaning through learning. Never assume the third
candidate remains the same text throughout the run.
"""
import pathlib
import re
import subprocess
import sys

probe = pathlib.Path(__file__).resolve().parent
words = ["kanji", "hashi"] * 10
sequence = []
for i, word in enumerate(words):
    if i:
        sequence.append("TYPE:" + word)
    sequence += ["SPACE", "SPACE", "AUXCOMMIT3"]
tag = "regression-repeat20"
result = subprocess.run([
    sys.executable, str(probe / "run_probe.py"), "convert", "--word", words[0],
    "--keys", ",".join(sequence), "--aux-identity", "--aux-visible-only",
    "--exit-style", "quick", "--tag", tag,
], capture_output=True, text=True, timeout=45)
if result.returncode:
    print(result.stdout + result.stderr)
    raise SystemExit(result.returncode)

visible = False
page = []
page_start = 0
pending = None
commits = []
for line in (probe / (tag + ".log")).read_text().splitlines():
    if line.startswith("aux_lookup_visible="):
        visible = line.endswith("=1")
    match = re.match(r"aux_lookup_page total=(\d+) ordinal=(\d+) page_count=(\d+) page_ordinal=(\d+)", line)
    if match:
        _, ordinal, _, page_ordinal = map(int, match.groups())
        page_start = ordinal - page_ordinal
        page = []
    match = re.match(r"aux_candidate encoding=0 length=\d+ text=(.*)", line)
    if match:
        page.append(match.group(1))
    match = re.match(r"send_aux_lookup action=1 ordinal=(\d+)", line)
    if match:
        index = int(match.group(1)) - 1 - page_start
        assert visible and 0 <= index < len(page), "selection outside the active cached page"
        assert pending is None, "previous selection did not commit"
        pending = page[index]
    match = re.match(r"commit encoding=0 length=\d+ text=(.*)", line)
    if match:
        text = match.group(1)
        assert pending == text, f"candidate/commit mismatch: {pending!r} != {text!r}"
        commits.append(text)
        pending = None

assert pending is None and not visible and len(commits) == len(words)
print(f"PASS {len(commits)}/{len(words)} same-session commits match their current AUX candidates")
print("Commits: " + ", ".join(commits))
