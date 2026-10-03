#!/usr/bin/env python3
"""Compare AUX initialization subsets/order on fresh single-session stores.

The metadata trace calls the original LE setters unchanged. Feature flags 0/1
are tested as raw protocol values, not as claims of GUI feature compatibility.
"""
import pathlib
import re
import subprocess
import sys

probe = pathlib.Path(__file__).resolve().parent
plans = [
    "basic", "generic", "list", "negotiate0", "negotiate1",
    "generic,negotiate1", "list,negotiate1", "basic,negotiate0",
    "basic,negotiate1", "list,basic", "list,basic,negotiate1",
    "negotiate1,basic", "list,negotiate1,basic", "generic,basic,negotiate1",
]
failed = []
for plan in plans:
    tag = "regression-handshake-" + plan.replace(",", "-")
    result = subprocess.run([
        sys.executable, str(probe / "run_probe.py"), "convert", "--word", "kanji",
        "--keys", "SPACE,SPACE,AUXPAGEDOWN,1", "--aux-handshake", plan,
        "--aux-visible-only", "--trace-engine", "--exit-style", "quick", "--tag", tag,
    ], capture_output=True, text=True, timeout=45)
    path = probe / (tag + ".log")
    log = path.read_text() if path.exists() else result.stdout + result.stderr
    steps = plan.split(",")
    has_basic = "basic" in steps
    # Without BasicAux, the host rejects page movement and numeric 1 selects
    # the first normal candidate (感じ). With BasicAux, it is page-2 first (完二).
    commits = re.findall(r"^commit encoding=0 length=\d+ text=(.*)$", log, re.MULTILINE)
    ok = result.returncode == 0 and commits == ["完二" if has_basic else "感じ"]
    ok = ok and ("aux_lookup_visible=1" in log) == has_basic
    ok = ok and ("aux_lookup_page total=39 ordinal=10" in log) == has_basic
    ok = ok and ("reject_aux_selection token=AUXPAGEDOWN reason=lookup-not-visible" in log) != has_basic
    ok = ok and log.count("aux_metadata list_version=0x11006 result=1") == (2 if "list" in steps else 0)
    negotiated_entries = 0
    for i, step in enumerate(steps):
        if step.startswith("negotiate"):
            # GRP_Negotiate modifies only AUX entries already bound to this
            # session. A response is returned even with no registered entries.
            entries = len({s for s in steps[:i] if s in {"basic", "generic"}})
            negotiated_entries += entries
            flag = "0" if step == "negotiate0" else "0x1"
            ok = ok and log.count(f"aux_metadata func_flag={flag} result=1") == entries
            ok = ok and "aux_handshake_reply integers=7 strings=2 values=0x7,0x2,0xff300000,0x2a,0,0x11006,0x1" in log
    ok = ok and log.count("aux_metadata negotiate_version=0x11006 result=1") == negotiated_entries
    print(f"{'PASS' if ok else 'FAIL'} {plan}: basic={has_basic}, negotiated_entries={negotiated_entries}, commits={commits!r}")
    if not ok:
        failed.append(plan)
print(f"{len(plans) - len(failed)}/{len(plans)} AUX handshake cases passed")
raise SystemExit(bool(failed))
