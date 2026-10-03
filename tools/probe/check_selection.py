#!/usr/bin/env python3
"""Fresh-store selection regressions; requires the already-built LE probe.

No bridge, operation remap, core calls or GUI libraries are used in these cases.
Quick shutdown only avoids the separately documented destructor failure.
"""
import pathlib
import re
import subprocess
import sys

probe = pathlib.Path(__file__).resolve().parent
cases = [
    ("kanji-digit1", "kanji", "SPACE,SPACE,1", "感じ", False, []),
    ("kanji-digit3", "kanji", "SPACE,SPACE,3", "幹事", False, []),
    ("hashi-up", "hashi", "SPACE,SPACE,UPSYM,ENTER", "橋", False, []),
    ("hashi-cycle", "hashi", "SPACE,SPACE,SPACE,ENTER", "箸", False, []),
    ("aux-kanji-select3", "kanji", "SPACE,SPACE,AUXSELECT3,ENTER", "幹事", True,
     ["aux_lookup_visible=1", "aux_lookup_current ordinal=3 page_ordinal=3 visible=1"]),
    ("aux-kanji-select10", "kanji", "SPACE,SPACE,AUXSELECT10,ENTER", "完二", True,
     ["aux_lookup_page total=39 ordinal=10 page_count=9 page_ordinal=1 visible=1"]),
    ("aux-kanji-toggle", "kanji", "SPACE,SPACE,AUXSELECT3,AUXSELECT1,AUXSELECT2,ENTER", "漢字", True,
     ["aux_lookup_current ordinal=1 page_ordinal=1 visible=1", "aux_lookup_current ordinal=2 page_ordinal=2 visible=1"]),
    ("aux-kanji-commit3", "kanji", "SPACE,SPACE,AUXCOMMIT3,AUXSELECT1", "幹事", True,
     ["aux_lookup_visible=0", "reject_aux_selection token=AUXSELECT1 reason=lookup-not-visible"]),
    ("aux-kanji-range", "kanji", "SPACE,SPACE,AUXSELECT999,ENTER", "漢字", True,
     ["reject_aux_selection token=AUXSELECT999 reason=out-of-range limit=39"]),
    ("aux-nihongo-cache", "nihongo", "SPACE,SPACE,AUXSELECT1,ENTER", "にほんご", True,
     ["aux_lookup_page total=2 ordinal=2 page_count=2 page_ordinal=2 visible=0",
      "reject_aux_selection token=AUXSELECT1 reason=lookup-not-visible"]),
    ("nihongo-reading-control", "nihongo", "SPACE,SPACE,SPACE,ENTER", "にほんご", False, []),
    ("nihongo-return-control", "nihongo", "SPACE,SPACE,SPACE,SPACE,ENTER", "日本語", False, []),
    ("aux-escape", "kanji", "SPACE,SPACE,ESC,AUXSELECT3,ENTER", [], True,
     ["reject_aux_selection token=AUXSELECT3 reason=lookup-not-visible", "forwarded_key code=10"]),
    ("aux-escape-newword", "kanji", "SPACE,SPACE,ESC,AUXSELECT3,TYPE:hashi,SPACE,SPACE,AUXSELECT3,ENTER", "箸", True,
     ["reject_aux_selection token=AUXSELECT3 reason=lookup-not-visible"]),
    ("aux-reset-noop", "kanji", "SPACE,SPACE,RESET,AUXSELECT3,ENTER", "幹事", True,
     ["reset_return <null>", "reset_checkpoint aux_lookup_visible=1"]),
    ("aux-refocus", "kanji", "SPACE,SPACE,UNFOCUS,AUXSELECT3,FOCUS,AUXSELECT3,ENTER", "幹事", True,
     ["focus_checkpoint focused=0 aux_lookup_visible=0", "reject_aux_selection token=AUXSELECT3 reason=lookup-not-visible",
      "focus_checkpoint focused=1 aux_lookup_visible=1"]),
    ("aux-repeat-learn", "kanji", "SPACE,SPACE,AUXCOMMIT3,TYPE:hashi,SPACE,SPACE,AUXCOMMIT3,TYPE:kanji,SPACE,SPACE,AUXCOMMIT1",
     ["幹事", "箸", "幹事"], True, []),
    ("aux-next", "kanji", "SPACE,SPACE,AUXNEXT,ENTER", "幹事", True,
     ["send_aux_lookup action=4", "aux_lookup_current ordinal=3 page_ordinal=3 visible=1"]),
    ("aux-prev", "kanji", "SPACE,SPACE,AUXPREV,ENTER", "感じ", True,
     ["send_aux_lookup action=5", "aux_lookup_current ordinal=1 page_ordinal=1 visible=1"]),
    ("aux-page-next", "kanji", "SPACE,SPACE,AUXPAGEDOWN,1", "完二", True,
     ["send_aux_lookup action=6", "aux_lookup_page total=39 ordinal=10 page_count=9 page_ordinal=1 visible=1"]),
    ("aux-page-prev", "kanji", "SPACE,SPACE,AUXSELECT10,AUXPAGEUP,1", "感じ", True,
     ["send_aux_lookup action=7", "aux_lookup_page total=39 ordinal=1 page_count=9 page_ordinal=1 visible=1"]),
    ("aux-page-wrap", "kanji", "SPACE,SPACE,AUXPAGEUP,AUXPAGEDOWN,1", "感じ", True,
     ["aux_lookup_page total=39 ordinal=37 page_count=3 page_ordinal=1 visible=1",
      "aux_lookup_page total=39 ordinal=1 page_count=9 page_ordinal=1 visible=1"]),
    ("aux-last-page", "kanji", "SPACE,SPACE,AUXPAGEUP,AUXCOMMIT39", "観じ", True,
     ["aux_lookup_page total=39 ordinal=37 page_count=3 page_ordinal=1 visible=1", "send_aux_lookup action=1 ordinal=39"]),
    ("aux-page-hidden", "kanji", "SPACE,SPACE,UNFOCUS,AUXPAGEDOWN,FOCUS,AUXPAGEDOWN,1", "完二", True,
     ["reject_aux_selection token=AUXPAGEDOWN reason=lookup-not-visible", "focus_checkpoint focused=1 aux_lookup_visible=1"]),
]

failed = []
for name, word, keys, expected, identity, markers in cases:
    tag = "regression-" + name
    command = [sys.executable, str(probe / "run_probe.py"), "convert", "--word", word,
               "--keys", keys, "--exit-style", "quick", "--tag", tag]
    if identity:
        command += ["--aux-identity", "--aux-visible-only"]
    result = subprocess.run(command, capture_output=True, text=True, timeout=45)
    log_path = probe / (tag + ".log")
    log = log_path.read_text() if log_path.exists() else result.stdout + result.stderr
    commits = re.findall(r"^commit encoding=0 length=\d+ text=(.*)$", log, re.MULTILINE)
    expected_commits = [expected] if isinstance(expected, str) else expected
    ok = result.returncode == 0 and commits == expected_commits and all(m in log for m in markers)
    if identity and name != "aux-nihongo-cache":
        ok = ok and "aux_lookup_visible=1" in log and "aux_lookup_visible=0" in log
    if name == "aux-nihongo-cache":
        ok = ok and "aux_lookup_visible=1" not in log and "send_aux_lookup action=" not in log
    print(f"{'PASS' if ok else 'FAIL'} {name}: commits={commits!r}")
    if not ok:
        failed.append(name)

print(f"{len(cases) - len(failed)}/{len(cases)} selection cases passed")
raise SystemExit(bool(failed))
