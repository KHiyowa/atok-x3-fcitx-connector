#!/usr/bin/env python3
"""Check two real input sessions sharing one desktop, with explicit AUX handoff."""
import pathlib
import re
import subprocess
import sys

probe = pathlib.Path(__file__).resolve().parent
tag = "regression-adapter-two"
result = subprocess.run([
    sys.executable, str(probe / "run_probe.py"), "convert-two", "--aux-identity",
    "--aux-visible-only", "--exit-style", "quick", "--tag", tag,
], capture_output=True, text=True, timeout=45)
if result.returncode:
    print(result.stdout + result.stderr)
    raise SystemExit(result.returncode)
log = (probe / (tag + ".log")).read_text()
addresses = dict(re.findall(r"adapter_session name=([AB]) address=(0x[0-9a-f]+)", log))
assert len(addresses) == 2 and addresses["A"] != addresses["B"]
commits = re.findall(r"commit_session=(0x[0-9a-f]+)\ncommit encoding=0 length=\d+ text=(.*)", log)
assert commits == [(addresses["A"], "幹事"), (addresses["B"], "箸")], commits
for marker in [
    "name=A-held focused=0 visible=0 total=39 ordinal=3\nadapter_preedit encoding=0 length=2 text=幹事",
    "name=B-active focused=1 visible=1 total=9 ordinal=3\nadapter_preedit encoding=0 length=1 text=箸",
    "name=A-restored focused=1 visible=1 total=39 ordinal=3\nadapter_preedit encoding=0 length=2 text=幹事",
    "name=B-restored focused=1 visible=1 total=9 ordinal=3\nadapter_preedit encoding=0 length=1 text=箸",
    "name=A-final focused=0 visible=0 total=39 ordinal=3\nadapter_preedit encoding=0 length=0 text=",
    "name=B-final focused=0 visible=0 total=9 ordinal=3\nadapter_preedit encoding=0 length=0 text=",
]:
    assert marker in log, marker
print("PASS real LE: two session preedits/lookups preserved; commits routed to A=幹事, B=箸")
